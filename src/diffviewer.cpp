/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "diffviewer.h"

#include "diffhighlighter.h"
#include "gitrepository.h"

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

QString DiffViewer::tool(const QString &root)
{
    const GitRepository repository(root);
    for (const QString &key : {QStringLiteral("diff.guitool"), QStringLiteral("diff.tool")}) {
        const QString name = repository.config(key);
        // These need a terminal.
        if (!name.isEmpty() && !name.startsWith(QLatin1String("vimdiff")) && !name.startsWith(QLatin1String("nvimdiff")) && name != QLatin1String("emerge")) {
            return name;
        }
    }
    // The names of the programs are git's names for them as well.
    for (const QString &name : {QStringLiteral("kompare"), QStringLiteral("meld"), QStringLiteral("kdiff3")}) {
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

void DiffViewer::showUnified(const QString &root, const QList<GitStatus::Entry> &entries, QWidget *window)
{
    auto *dialog = new QDialog(window);
    dialog->setObjectName(QStringLiteral("gitDiffWindow"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(entries.size() == 1 ? i18nc("@title:window %1 is a file", "Changes of %1", entries.constFirst().path)
                                               : i18ncp("@title:window", "Changes of %1 File", "Changes of %1 Files", int(entries.size())));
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
    reader->setFuture(QtConcurrent::run([root, entries]() {
        const GitRepository repository(root);
        QStringList diffs;
        for (const GitStatus::Entry &entry : entries) {
            diffs.append(repository.diff(entry, GitRepository::DiffOf::WorkingTree));
        }
        return diffs.join(QLatin1Char('\n'));
    }));
    dialog->resize(900, 650);
    dialog->show(); // not modal: several can be open next to each other
}
