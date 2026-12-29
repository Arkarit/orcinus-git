/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "diffviewer.h"

#include "diffhighlighter.h"
#include "gitrepository.h"
#include "gitsettings.h"

#include <KLocalizedString>

#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFontDatabase>
#include <QFutureWatcher>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <functional>

namespace
{
bool isGraphical(const QString &name)
{
    // These need a terminal.
    return !name.isEmpty() && !name.startsWith(QLatin1String("vimdiff")) && !name.startsWith(QLatin1String("nvimdiff")) && name != QLatin1String("emerge");
}

/// Runs "git config --global". @return Its exit code, or -1 if git could not be started.
int globalConfig(const QStringList &arguments, QString *output, QString *error = nullptr)
{
    QProcess process;
    process.start(QStringLiteral("git"), QStringList{QStringLiteral("config"), QStringLiteral("--global")} + arguments);
    const bool finished = process.waitForFinished(10000) && process.exitStatus() == QProcess::NormalExit;
    if (output) {
        *output = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
    }
    if (error) {
        *error = finished ? QString::fromUtf8(process.readAllStandardError()).trimmed() : process.errorString();
    }
    return finished ? process.exitCode() : -1;
}
}

QStringList DiffViewer::installedTools()
{
    // The names of the programs are git's names for them as well.
    QStringList installed;
    for (const QString &name : {QStringLiteral("kompare"), QStringLiteral("meld"), QStringLiteral("kdiff3")}) {
        if (!QStandardPaths::findExecutable(name).isEmpty()) {
            installed.append(name);
        }
    }
    return installed;
}

QString DiffViewer::userTool()
{
    for (const QString &key : {QStringLiteral("diff.guitool"), QStringLiteral("diff.tool")}) {
        QString name;
        if (globalConfig({QStringLiteral("--get"), key}, &name) == 0 && isGraphical(name)) {
            return name;
        }
    }
    return QString();
}

QString DiffViewer::setUserTool(const QString &name)
{
    QString error;
    if (!name.isEmpty()) {
        const int code = globalConfig({QStringLiteral("diff.guitool"), name}, nullptr, &error);
        return code == 0 ? QString() : error.isEmpty() ? QStringLiteral("git config: %1").arg(code) : error;
    }
    // "Automatic": without a program in git. A diff.tool for the terminal stays.
    for (const QString &key : {QStringLiteral("diff.guitool"), QStringLiteral("diff.tool")}) {
        QString current;
        if (globalConfig({QStringLiteral("--get"), key}, &current) != 0 || (key == QLatin1String("diff.tool") && !isGraphical(current))) {
            continue;
        }
        const int code = globalConfig({QStringLiteral("--unset-all"), key}, nullptr, &error);
        if (code != 0) {
            return error.isEmpty() ? QStringLiteral("git config: %1").arg(code) : error;
        }
    }
    return QString();
}

namespace
{
/// Opens a window with a diff that @p read returns; it is called in another thread.
void showText(const QString &title, QWidget *window, const std::function<QString()> &read)
{
    auto *dialog = new QDialog(window);
    dialog->setObjectName(QStringLiteral("gitDiffWindow"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(title);
    auto *layout = new QVBoxLayout(dialog);
    auto *text = new QPlainTextEdit;
    text->setReadOnly(true);
    text->setLineWrapMode(QPlainTextEdit::NoWrap);
    text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    new DiffHighlighter(text->document());
    layout->addWidget(text);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    layout->addWidget(buttons);

    auto *reader = new QFutureWatcher<QString>(dialog);
    QObject::connect(reader, &QFutureWatcher<QString>::finished, text, [reader, text]() {
        text->setPlainText(reader->result());
    });
    reader->setFuture(QtConcurrent::run(read));
    dialog->resize(900, 650);
    dialog->show(); // not modal: several can be open next to each other
}
}

QString DiffViewer::tool(const QString &root)
{
    if (GitSettings::instance()->ownDiffWindow()) {
        return QString();
    }
    const GitRepository repository(root);
    for (const QString &key : {QStringLiteral("diff.guitool"), QStringLiteral("diff.tool")}) {
        const QString name = repository.config(key);
        if (isGraphical(name)) {
            return name;
        }
    }
    return installedTools().value(0);
}

QString DiffViewer::mergeTool(const QString &root)
{
    const QString configured = GitRepository(root).config(QStringLiteral("merge.tool"));
    if (!configured.isEmpty()) {
        return configured;
    }
    for (const QString &name : {QStringLiteral("kdiff3"), QStringLiteral("meld")}) {
        if (!QStandardPaths::findExecutable(name).isEmpty()) {
            return name;
        }
    }
    return QString();
}

void DiffViewer::compareWithBase(const QString &root, const GitStatus::Entry &entry, QWidget *window)
{
    const QString name = tool(root);
    if (name.isEmpty() || !GitRepository(root).hasCommits()) {
        showUnified(root, {entry}, window);
        return;
    }
    // Git prepares the old version, starts the program and cleans up afterwards.
    QProcess process;
    process.setProgram(QStringLiteral("git"));
    QStringList arguments{QStringLiteral("difftool"),
                          QStringLiteral("--no-prompt"),
                          QStringLiteral("--tool=") + name,
                          QStringLiteral("HEAD"),
                          QStringLiteral("--"),
                          GitRepository::literal(entry.path)};
    if (!entry.originalPath.isEmpty()) {
        arguments.append(GitRepository::literal(entry.originalPath));
    }
    process.setArguments(arguments);
    process.setWorkingDirectory(root);
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardOutputFile(QProcess::nullDevice());
    if (!process.startDetached()) {
        QMessageBox::warning(window, i18nc("@title:window", "Git"), i18nc("@info", "Git could not be started: %1", process.errorString()));
    }
}

void DiffViewer::compareWithParent(const QString &root, const QString &commit, bool hasParent, const GitStatus::Entry &entry, QWidget *window)
{
    const QString name = hasParent ? tool(root) : QString();
    if (!name.isEmpty()) {
        // Git prepares both versions, starts the program and cleans up afterwards.
        QStringList arguments{QStringLiteral("difftool"),
                              QStringLiteral("--no-prompt"),
                              QStringLiteral("--tool=") + name,
                              commit + QStringLiteral("^"),
                              commit,
                              QStringLiteral("--"),
                              GitRepository::literal(entry.path)};
        if (!entry.originalPath.isEmpty()) {
            arguments.append(GitRepository::literal(entry.originalPath));
        }
        QProcess process;
        process.setProgram(QStringLiteral("git"));
        process.setArguments(arguments);
        process.setWorkingDirectory(root);
        process.setStandardInputFile(QProcess::nullDevice());
        process.setStandardOutputFile(QProcess::nullDevice());
        if (process.startDetached()) {
            return;
        }
    }
    showText(i18nc("@title:window %1 is a file", "Changes of %1", entry.path), window, [root, commit, entry]() {
        return GitRepository(root).diffOfCommit(commit, entry);
    });
}

void DiffViewer::showStash(const QString &root, const QString &commit, const QString &name, QWidget *window)
{
    showText(i18nc("@title:window %1 is the name of a stash", "Stash “%1”", name), window, [root, commit]() {
        const GitRepository repository(root);
        const QList<GitStatus::Entry> files = repository.stashFiles(commit);
        QStringList diffs;
        for (const GitStatus::Entry &entry : files) {
            diffs.append(repository.diffOfCommit(GitRepository::stashCommitOf(commit, entry), entry));
        }
        return diffs.join(QLatin1Char('\n'));
    });
}

void DiffViewer::showUnified(const QString &root, const QList<GitStatus::Entry> &entries, QWidget *window)
{
    const QString title = entries.size() == 1 ? i18nc("@title:window %1 is a file", "Changes of %1", entries.constFirst().path)
                                              : i18ncp("@title:window", "Changes of %1 File", "Changes of %1 Files", int(entries.size()));
    showText(title, window, [root, entries]() {
        const GitRepository repository(root);
        QStringList diffs;
        for (const GitStatus::Entry &entry : entries) {
            diffs.append(repository.diff(entry, GitRepository::DiffOf::WorkingTree));
        }
        return diffs.join(QLatin1Char('\n'));
    });
}
