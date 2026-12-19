/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "newfileactions.h"

#include "gitoperations.h"
#include "gitrepository.h"

#include <KLocalizedString>

#include <QAction>
#include <QApplication>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QIcon>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QtConcurrent>

#include <algorithm>

NewFileActions::NewFileActions(QObject *parent)
    : QObject(parent)
{
    m_add = new QAction(QIcon::fromTheme(QStringLiteral("vcs-added"), QIcon::fromTheme(QStringLiteral("list-add"))), i18nc("@action:inmenu", "Git Add"), this);
    m_add->setObjectName(QStringLiteral("gitAdd"));
    connect(m_add, &QAction::triggered, this, &NewFileActions::add);
    m_ignore = new QAction(QIcon::fromTheme(QStringLiteral("view-hidden")), i18nc("@action:inmenu add to .gitignore", "Git Ignore"), this);
    m_ignore->setObjectName(QStringLiteral("gitIgnore"));
    connect(m_ignore, &QAction::triggered, this, [this]() {
        QStringList patterns;
        for (const QString &path : std::as_const(m_paths)) {
            patterns.append(GitRepository::ignorePattern(path));
        }
        ignore(patterns);
    });
    m_ignoreType = new QAction(QIcon::fromTheme(QStringLiteral("view-hidden")), QString(), this);
    m_ignoreType->setObjectName(QStringLiteral("gitIgnoreType"));
    connect(m_ignoreType, &QAction::triggered, this, [this]() {
        ignore({m_typePattern});
    });
    m_ignoreFolder = new QAction(QIcon::fromTheme(QStringLiteral("view-hidden")), QString(), this);
    m_ignoreFolder->setObjectName(QStringLiteral("gitIgnoreFolder"));
    connect(m_ignoreFolder, &QAction::triggered, this, [this]() {
        ignore({GitRepository::ignorePattern(m_folder)});
    });
}

NewFileActions::~NewFileActions() = default;

QList<QAction *> NewFileActions::actionsFor(const QString &root, const QStringList &paths)
{
    m_root = root;
    m_paths = paths;
    m_typePattern.clear();
    if (root.isEmpty() || paths.isEmpty()) {
        return {};
    }
    const bool enabled = !GitOperations::instance()->isRunning(root);
    for (QAction *action : {m_add, m_ignore, m_ignoreType, m_ignoreFolder}) {
        action->setEnabled(enabled);
    }
    QList<QAction *> actions{m_add, m_ignore};

    // Files that are all in one new folder, e.g. what a compiler has written.
    m_folder = paths.constFirst().endsWith(QLatin1Char('/')) ? QString() : GitRepository(root).newFolderOf(paths.constFirst());
    const bool oneFolder = !m_folder.isEmpty() && std::all_of(paths.cbegin(), paths.cend(), [this](const QString &path) {
        return path.startsWith(m_folder);
    });
    if (oneFolder) {
        QString shownFolder = m_folder;
        m_ignoreFolder->setText(
            i18nc("@action:inmenu add to .gitignore, %1 is a folder", "Git Ignore Folder %1", shownFolder.replace(QLatin1Char('&'), QLatin1String("&&"))));
        actions.append(m_ignoreFolder);
    }

    // All of one type, e.g. "*.log"; not for a file like ".log", which is only a suffix.
    QString suffix;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (path.endsWith(QLatin1Char('/')) || info.completeBaseName().isEmpty() || info.suffix().isEmpty() || (!suffix.isEmpty() && suffix != info.suffix())) {
            return actions;
        }
        suffix = info.suffix();
    }
    m_typePattern = QLatin1String("*.") + GitRepository::ignorePattern(suffix).mid(1);
    QString shown = QLatin1String("*.") + suffix;
    m_ignoreType->setText(
        i18nc("@action:inmenu add to .gitignore, %1 is a pattern like *.log", "Git Ignore All %1", shown.replace(QLatin1Char('&'), QLatin1String("&&"))));
    actions.append(m_ignoreType);
    return actions;
}

void NewFileActions::add()
{
    addFiles(m_root, m_paths, QApplication::activeWindow());
}

void NewFileActions::addFiles(const QString &root, const QStringList &paths, QWidget *parentWindow)
{
    const QPointer<QWidget> window = parentWindow;
    // In a worker: a folder may have many files.
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, root, paths, window, count = int(paths.size())]() {
        watcher->deleteLater();
        const QString error = watcher->result();
        GitOperations::instance()->notifyChanged(
            root,
            error.isEmpty()
                ? i18ncp("@info:status", "Added %1 item. The next commit can include it.", "Added %1 items. The next commit can include them.", count)
                : QString());
        if (!error.isEmpty()) {
            QMessageBox box(QMessageBox::Warning, i18nc("@title:window", "Git Add"), error, QMessageBox::NoButton, window);
            box.setTextFormat(Qt::PlainText);
            QPushButton *setUp = nullptr;
            if (GitRepository(root).lfsBlocksAdding(paths)) {
                setUp = box.addButton(i18nc("@action:button", "Set Up LFS"), QMessageBox::AcceptRole);
                box.addButton(QMessageBox::Cancel);
            } else {
                box.addButton(QMessageBox::Ok);
            }
            const QPointer<NewFileActions> self(this); // the view may be closed meanwhile
            box.exec();
            if (self && setUp && box.clickedButton() == setUp) {
                const QString setUpError = GitRepository(root).setUpLfs();
                if (!setUpError.isEmpty()) {
                    QMessageBox::warning(window, i18nc("@title:window", "Git Add"), setUpError);
                }
                if (GitRepository(root).lfsState() == GitRepository::LfsState::Working) {
                    addFiles(root, paths, window);
                }
            }
        }
    });
    watcher->setFuture(QtConcurrent::run([root, paths]() {
        return GitRepository(root).add(paths);
    }));
}

void NewFileActions::ignore(const QStringList &patterns)
{
    const QString error = GitRepository(m_root).ignore(patterns);
    if (!error.isEmpty()) {
        QMessageBox::warning(QApplication::activeWindow(), i18nc("@title:window", "Git Ignore"), error);
        return;
    }
    GitOperations::instance()->notifyChanged(m_root,
                                             i18nc("@info:status %1 is a list of patterns", "Added to .gitignore: %1", patterns.join(QLatin1String(", "))));
}

#include "moc_newfileactions.cpp"
