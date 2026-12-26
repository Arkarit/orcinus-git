/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitplugin.h"

#include "gitoperations.h"
#include "gitrepository.h"
#include "gitsettings.h"
#include "gitwindowextension.h"
#include "lfsactions.h"
#include "newfileactions.h"
#include "workingtreewindow.h"

#include <KFileItem>
#include <KLocalizedString>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>

GitPlugin::GitPlugin(QObject *parent)
    : KVersionControlPlugin(parent)
{
    m_commitAction = new QAction(QIcon::fromTheme(QStringLiteral("vcs-commit")), i18nc("@action:inmenu", "Git Commit…"), this);
    connect(m_commitAction, &QAction::triggered, this, &GitPlugin::commit);
    m_overviewAction = new QAction(QIcon::fromTheme(QStringLiteral("vcs-diff")), i18nc("@action:inmenu", "Git Check for Modifications…"), this);
    connect(m_overviewAction, &QAction::triggered, this, &GitPlugin::checkForModifications);
    m_newFileActions = new NewFileActions(this);
    m_lfsActions = new LfsActions(this);
    connect(GitOperations::instance(), &GitOperations::repositoryChanged, this, &GitPlugin::repositoryChanged);
    m_untrackedMarksFolders = GitSettings::instance()->untrackedMarksFolders();
    connect(GitSettings::instance(), &GitSettings::changed, this, [this]() {
        const bool marks = GitSettings::instance()->untrackedMarksFolders();
        if (m_untrackedMarksFolders.exchange(marks) != marks) {
            Q_EMIT itemVersionsChanged();
        }
    });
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
    if (root != m_root) {
        m_statusOf.clear();
    }
    m_root = root;
    m_shownRoot = QDir(shownRoot).canonicalPath() == root ? shownRoot : root;
    m_status = status;
    m_statusOf.insert(QDir::cleanPath(directory), status);
    locker.unlock();
    GitOperations::instance()->notifyStatusRead(root);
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
    const QString path = relativePath(item);
    return path.isNull() ? UnversionedVersion : m_status.versionOf(path, item.isDir(), m_untrackedMarksFolders);
}

QString GitPlugin::relativePath(const KFileItem &item) const
{
    const QString path = QDir(m_shownRoot).relativeFilePath(item.localPath());
    if (path.startsWith(QLatin1String("../")) || path == QLatin1String("..")) {
        return QString();
    }
    return path == QLatin1String(".") ? QStringLiteral("") : path;
}

const GitStatus &GitPlugin::statusOf(const KFileItem &item) const
{
    const QString folder = QFileInfo(QDir::cleanPath(item.localPath())).path();
    const auto found = m_statusOf.constFind(folder);
    return found != m_statusOf.cend() ? *found : m_status;
}

QList<QAction *> GitPlugin::versionControlActions(const KFileItemList &items) const
{
    QMutexLocker locker(&m_mutex);
    QStringList newFiles;
    QStringList versionedFiles;
    m_chosen.clear();
    bool rootChosen = false;
    for (const KFileItem &item : items) {
        const QString path = relativePath(item);
        rootChosen = rootChosen || path.isEmpty();
        m_chosen.append(item.isDir() ? path + QLatin1Char('/') : path);
        const GitStatus &status = statusOf(item);
        if (!path.isEmpty() && status.versionOf(path, item.isDir()) == UnversionedVersion) {
            newFiles.append(item.isDir() ? path + QLatin1Char('/') : path);
        } else if (!path.isEmpty() && !item.isDir() && status.versionOf(path, false) != IgnoredVersion) {
            versionedFiles.append(path);
        }
    }
    if (rootChosen) {
        m_chosen.clear(); // all of it
    }
    m_overviewAction->setEnabled(!m_root.isEmpty());
    m_commitAction->setEnabled(!m_root.isEmpty() && !GitOperations::instance()->isRunning(m_root));
    return QList<QAction *>{m_commitAction, m_overviewAction} + m_newFileActions->actionsFor(m_root, newFiles)
        + m_lfsActions->actionsFor(m_root, newFiles, versionedFiles);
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

void GitPlugin::checkForModifications()
{
    QString root;
    QStringList chosen;
    {
        QMutexLocker locker(&m_mutex);
        root = m_root;
        chosen = m_chosen;
    }
    WorkingTreeWindow::open(root, chosen, GitWindowExtension::contextOf(QApplication::activeWindow()));
}

void GitPlugin::commit()
{
    QString root;
    QStringList chosen;
    {
        QMutexLocker locker(&m_mutex);
        root = m_root;
        chosen = m_chosen;
    }
    GitWindowExtension::startCommit(root, QApplication::activeWindow(), chosen);
}

#include "moc_gitplugin.cpp"
