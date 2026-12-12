/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitplugin.h"

#include "commitdialog.h"
#include "gitoperations.h"
#include "gitrepository.h"

#include <KFileItem>
#include <KLocalizedString>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QIcon>

GitPlugin::GitPlugin(QObject *parent)
    : KVersionControlPlugin(parent)
{
    m_commitAction = new QAction(QIcon::fromTheme(QStringLiteral("vcs-commit")), i18nc("@action:inmenu", "Git Commit…"), this);
    connect(m_commitAction, &QAction::triggered, this, &GitPlugin::commit);
    connect(GitOperations::instance(), &GitOperations::repositoryChanged, this, &GitPlugin::repositoryChanged);
}

GitPlugin::~GitPlugin() = default;

QString GitPlugin::fileName() const
{
    return QStringLiteral(".git");
}

QString GitPlugin::localRepositoryRoot(const QString &directory) const
{
    return GitRepository::findRoot(directory);
}

bool GitPlugin::beginRetrieval(const QString &directory)
{
    const QString root = GitRepository::topLevel(directory);
    if (root.isEmpty()) {
        return false;
    }
    const GitStatus status = GitRepository(root).status(QDir(directory).canonicalPath());
    const QString shownRoot = GitRepository::findRoot(directory);
    QMutexLocker locker(&m_mutex);
    m_root = root;
    m_shownRoot = QDir(shownRoot).canonicalPath() == root ? shownRoot : root;
    m_status = status;
    return true;
}

void GitPlugin::endRetrieval()
{
}

KVersionControlPlugin::ItemVersion GitPlugin::itemVersion(const KFileItem &item) const
{
    QMutexLocker locker(&m_mutex);
    if (m_root.isEmpty()) {
        return UnversionedVersion;
    }
    const QString path = QDir(m_shownRoot).relativeFilePath(item.localPath());
    if (path.startsWith(QLatin1String("../")) || path == QLatin1String("..")) {
        return UnversionedVersion;
    }
    return m_status.versionOf(path == QLatin1String(".") ? QString() : path, item.isDir());
}

QList<QAction *> GitPlugin::versionControlActions(const KFileItemList &items) const
{
    Q_UNUSED(items)
    QMutexLocker locker(&m_mutex);
    m_commitAction->setEnabled(!m_root.isEmpty());
    return {m_commitAction};
}

QList<QAction *> GitPlugin::outOfVersionControlActions(const KFileItemList &items) const
{
    Q_UNUSED(items)
    return {};
}

void GitPlugin::repositoryChanged(const QString &root, const QString &message)
{
    {
        QMutexLocker locker(&m_mutex);
        if (m_root != root) {
            return;
        }
    }
    if (!message.isEmpty()) {
        Q_EMIT operationCompletedMessage(message);
    }
    Q_EMIT itemVersionsChanged();
}

void GitPlugin::commit()
{
    QString root;
    {
        QMutexLocker locker(&m_mutex);
        root = m_root;
    }
    if (root.isEmpty()) {
        return;
    }
    CommitDialog dialog(root, QApplication::activeWindow());
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    Q_EMIT operationCompletedMessage(i18nc("@info:status", "Committed %1 to %2.", dialog.committedSummary(), QDir(root).dirName()));
    Q_EMIT itemVersionsChanged();
}

#include "moc_gitplugin.cpp"
