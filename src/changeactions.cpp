/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "changeactions.h"

#include "diffviewer.h"
#include "gitoperations.h"
#include "gitrepository.h"
#include "revertdialog.h"
#include "stashdialog.h"

#include <KLocalizedString>

#include <QAction>
#include <QApplication>
#include <QIcon>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QPushButton>

#include <algorithm>

namespace
{
bool isChange(KVersionControlPlugin::ItemVersion version)
{
    switch (version) {
    case KVersionControlPlugin::LocallyModifiedVersion:
    case KVersionControlPlugin::LocallyModifiedUnstagedVersion:
    case KVersionControlPlugin::AddedVersion:
    case KVersionControlPlugin::RemovedVersion:
    case KVersionControlPlugin::MissingVersion:
        return true;
    default:
        return false;
    }
}
}

ChangeActions::ChangeActions(QObject *parent)
    : QObject(parent)
{
    m_revert = new QAction(QIcon::fromTheme(QStringLiteral("edit-undo")), i18nc("@action:inmenu Git: undo the changes since the last commit", "Revert…"), this);
    m_revert->setObjectName(QStringLiteral("gitRevert"));
    connect(m_revert, &QAction::triggered, this, [this]() {
        RevertDialog::open(m_root, QApplication::activeWindow(), m_paths);
    });
    m_stash = new QAction(QIcon::fromTheme(QStringLiteral("vcs-stash")), i18nc("@action:inmenu Git", "Stash Changes…"), this);
    m_stash->setObjectName(QStringLiteral("gitStashChanges"));
    connect(m_stash, &QAction::triggered, this, [this]() {
        StashDialog::open(m_root, QApplication::activeWindow(), m_paths);
    });
    m_undoAdd = new QAction(QIcon::fromTheme(QStringLiteral("list-remove")), i18nc("@action:inmenu Git: the file is no longer added", "Undo Add"), this);
    m_undoAdd->setObjectName(QStringLiteral("gitUndoAdd"));
    connect(m_undoAdd, &QAction::triggered, this, &ChangeActions::undoAdd);
    m_stopVersioning = new QAction(QIcon::fromTheme(QStringLiteral("vcs-removed")), QString(), this);
    m_stopVersioning->setObjectName(QStringLiteral("gitStopVersioning"));
    connect(m_stopVersioning, &QAction::triggered, this, &ChangeActions::stopVersioning);

    m_editConflicts = new QAction(QIcon::fromTheme(QStringLiteral("vcs-merge")), i18nc("@action:inmenu Git", "Edit Conflicts…"), this);
    m_editConflicts->setObjectName(QStringLiteral("gitEditConflicts"));
    connect(m_editConflicts, &QAction::triggered, this, &ChangeActions::editConflicts);
    m_useMine = new QAction(this);
    m_useMine->setObjectName(QStringLiteral("gitUseMine"));
    connect(m_useMine, &QAction::triggered, this, [this]() {
        resolve(m_useMine->text(), [root = m_root, paths = m_paths]() {
            return GitRepository(root).resolveWith(paths, GitRepository::Side::Mine);
        });
    });
    m_useTheirs = new QAction(this);
    m_useTheirs->setObjectName(QStringLiteral("gitUseTheirs"));
    connect(m_useTheirs, &QAction::triggered, this, [this]() {
        resolve(m_useTheirs->text(), [root = m_root, paths = m_paths]() {
            return GitRepository(root).resolveWith(paths, GitRepository::Side::Theirs);
        });
    });
    m_markResolved =
        new QAction(QIcon::fromTheme(QStringLiteral("dialog-ok-apply")), i18nc("@action:inmenu Git: the conflicts are resolved", "Mark as Resolved"), this);
    m_markResolved->setObjectName(QStringLiteral("gitMarkResolved"));
    connect(m_markResolved, &QAction::triggered, this, [this]() {
        resolve(i18nc("@title:window", "Mark as Resolved"), [root = m_root, paths = m_paths]() {
            return GitRepository(root).markResolved(paths);
        });
    });
}

ChangeActions::~ChangeActions() = default;

QList<QAction *> ChangeActions::actionsFor(const QString &root, const QList<Item> &items)
{
    m_root = root;
    m_paths.clear();
    if (root.isEmpty() || items.isEmpty()) {
        return {};
    }
    for (const Item &item : items) {
        m_paths.append(item.path);
    }
    const bool wholeTree = m_paths.contains(QLatin1String("/"));
    if (wholeTree) {
        m_paths.clear(); // RevertDialog lists all changes then
    }
    const bool enabled = !GitOperations::instance()->isRunning(root);
    for (QAction *action : {m_revert, m_stash, m_undoAdd, m_stopVersioning, m_editConflicts, m_useMine, m_useTheirs, m_markResolved}) {
        action->setEnabled(enabled);
    }

    QList<QAction *> actions;
    const bool conflicts = std::all_of(items.cbegin(), items.cend(), [](const Item &item) {
        return item.version == KVersionControlPlugin::ConflictingVersion && !item.path.endsWith(QLatin1Char('/'));
    });
    const GitRepository repository(root);
    const GitRepository::Pending pending = conflicts ? repository.pending() : GitRepository::Pending::None;
    if (conflicts && pending != GitRepository::Pending::Rebase) {
        // Named after the branches: "mine" and "theirs" are easily mixed up.
        const QString current = repository.currentBranch();
        const QString merged = pending == GitRepository::Pending::Merge ? repository.mergingBranch() : QString();
        const auto escaped = [](QString text) {
            return text.replace(QLatin1Char('&'), QLatin1String("&&"));
        };
        m_useMine->setText(current.isEmpty() || pending == GitRepository::Pending::None
                               ? i18nc("@action:inmenu Git: resolve conflicts", "Use the Current Version")
                               : i18nc("@action:inmenu Git: resolve conflicts, %1 is a branch", "Use the Version of %1", escaped(current)));
        m_useTheirs->setText(merged.isEmpty()
                                 ? i18nc("@action:inmenu Git: resolve conflicts with the merged or brought back version", "Use the Incoming Version")
                                 : i18nc("@action:inmenu Git: resolve conflicts, %1 is a branch", "Use the Version of %1", escaped(merged)));
        return {m_editConflicts, m_useMine, m_useTheirs, m_markResolved};
    }
    if (std::any_of(items.cbegin(), items.cend(), [](const Item &item) {
            return isChange(item.version);
        })) {
        actions.append(m_revert);
        if (!wholeTree) { // there the menu Stash has it
            actions.append(m_stash);
        }
    }
    if (std::all_of(items.cbegin(), items.cend(), [](const Item &item) {
            return item.version == KVersionControlPlugin::AddedVersion && !item.path.endsWith(QLatin1Char('/'));
        })) {
        actions.append(m_undoAdd);
    }
    // Not for the whole working tree: git would forget every file.
    const bool versioned = !wholeTree && std::all_of(items.cbegin(), items.cend(), [](const Item &item) {
        switch (item.version) {
        case KVersionControlPlugin::NormalVersion:
        case KVersionControlPlugin::LocallyModifiedVersion:
        case KVersionControlPlugin::LocallyModifiedUnstagedVersion:
            return true;
        default:
            return false;
        }
    });
    if (versioned) {
        const bool several = items.size() > 1 || items.constFirst().path.endsWith(QLatin1Char('/'));
        m_stopVersioning->setText(several ? i18nc("@action:inmenu Git: git forgets the files, they stay on the disk", "Stop Versioning (Keep Files)")
                                          : i18nc("@action:inmenu Git: git forgets the file, it stays on the disk", "Stop Versioning (Keep File)"));
        actions.append(m_stopVersioning);
    }
    return actions;
}

void ChangeActions::undoAdd()
{
    GitRepository::RevertPlan plan;
    plan.unadded = m_paths;
    const QString error = GitRepository(m_root).revert(plan);
    if (!error.isEmpty()) {
        QMessageBox::warning(QApplication::activeWindow(), i18nc("@title:window", "Undo Add"), error);
        return;
    }
    GitOperations::instance()->notifyChanged(m_root,
                                             i18ncp("@info:status",
                                                    "%1 file is no longer added. It stays on the disk.",
                                                    "%1 files are no longer added. They stay on the disk.",
                                                    int(m_paths.size())));
}

void ChangeActions::stopVersioning()
{
    const QString root = m_root;
    const QStringList paths = m_paths;
    const QString what = paths.size() == 1 ? paths.constFirst() : i18ncp("@info", "%1 item", "%1 items", int(paths.size()));
    QMessageBox question(QMessageBox::Question,
                         i18nc("@title:window", "Stop Versioning"),
                         i18nc("@info %1 is a file name or a number of items",
                               "Git stops versioning %1. Your copy stays on the disk.\n\n"
                               "When you commit this, it is deleted in the repository, and for everybody who gets the commit.",
                               what),
                         QMessageBox::NoButton,
                         QApplication::activeWindow());
    question.setTextFormat(Qt::PlainText);
    QPushButton *ignore = question.addButton(i18nc("@action:button", "Stop Versioning and Ignore"), QMessageBox::AcceptRole);
    QPushButton *stop = question.addButton(i18nc("@action:button", "Stop Versioning"), QMessageBox::AcceptRole);
    question.addButton(QMessageBox::Cancel);
    question.setDefaultButton(QMessageBox::Cancel);
    question.exec();
    if (question.clickedButton() != ignore && question.clickedButton() != stop) {
        return;
    }
    const GitRepository repository(root);
    QString error = repository.stopVersioning(paths);
    if (error.isEmpty() && question.clickedButton() == ignore) {
        QStringList patterns;
        for (const QString &path : paths) {
            patterns.append(GitRepository::ignorePattern(path));
        }
        error = repository.ignore(patterns);
    }
    if (!error.isEmpty()) {
        QMessageBox::warning(QApplication::activeWindow(), i18nc("@title:window", "Stop Versioning"), error);
    }
    GitOperations::instance()->notifyChanged(root,
                                             error.isEmpty() ? i18ncp("@info:status",
                                                                      "Git no longer versions %1 item. The next commit deletes it in the repository.",
                                                                      "Git no longer versions %1 items. The next commit deletes them in the repository.",
                                                                      int(paths.size()))
                                                             : QString());
}

void ChangeActions::editConflicts()
{
    const QString root = m_root;
    const QStringList paths = m_paths;
    const QPointer<QWidget> window = QApplication::activeWindow();
    const QString tool = DiffViewer::mergeTool(root);
    if (tool.isEmpty()) {
        QMessageBox::information(window,
                                 i18nc("@title:window", "Edit Conflicts"),
                                 i18nc("@info",
                                       "There is no program to resolve conflicts with. Install KDiff3 or Meld, or open the file in an editor: "
                                       "keep what you want between the markers <<<<<<< and >>>>>>>, remove the markers, then choose Mark as Resolved."));
        return;
    }
    // Git prepares the versions, starts the program, and marks the files as resolved when it saved them.
    auto *process = new QProcess(this);
    GitRepository::setUpProcess(process, root);
    process->setStandardInputFile(QProcess::nullDevice());
    QStringList arguments{QStringLiteral("-c"),
                          QStringLiteral("mergetool.keepBackup=false"),
                          QStringLiteral("mergetool"),
                          QStringLiteral("--no-prompt"),
                          QStringLiteral("--tool=") + tool,
                          QStringLiteral("--")};
    for (const QString &path : paths) {
        arguments.append(GitRepository::literal(path));
    }
    connect(process, &QProcess::finished, this, [process, root]() {
        process->deleteLater();
        GitOperations::instance()->notifyChanged(root, QString());
    });
    connect(process, &QProcess::errorOccurred, this, [process, window](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            QMessageBox::warning(window, i18nc("@title:window", "Edit Conflicts"), i18nc("@info", "Git could not be started: %1", process->errorString()));
            process->deleteLater();
        }
    });
    process->start(QStringLiteral("git"), arguments);
}

void ChangeActions::resolve(const QString &title, const std::function<QString()> &resolution)
{
    const QString root = m_root;
    const int count = int(m_paths.size());
    const QString error = resolution();
    if (!error.isEmpty()) {
        QMessageBox box(QMessageBox::Warning, QString(title).remove(QLatin1Char('&')), error, QMessageBox::Ok, QApplication::activeWindow());
        box.setTextFormat(Qt::PlainText);
        box.exec();
    }
    GitOperations::instance()->notifyChanged(
        root,
        error.isEmpty() ? i18ncp("@info:status", "Resolved %1 file. Commit it to finish.", "Resolved %1 files. Commit them to finish.", count) : QString());
}

#include "moc_changeactions.cpp"
