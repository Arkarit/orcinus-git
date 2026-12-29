/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitplugin.h"

#include "changeactions.h"
#include "gitoperations.h"
#include "gitrepository.h"
#include "gitsettings.h"
#include "gitwindowextension.h"
#include "lfsactions.h"
#include "logwindow.h"
#include "newfileactions.h"
#include "stashmenu.h"
#include "workingtreewindow.h"

#include <KFileItem>
#include <KLocalizedString>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QMenu>

GitPlugin::GitPlugin(QObject *parent)
    : KVersionControlPlugin(parent)
{
    m_commitAction = new QAction(QIcon::fromTheme(QStringLiteral("vcs-commit")), i18nc("@action:inmenu", "Git Commit…"), this);
    connect(m_commitAction, &QAction::triggered, this, &GitPlugin::commit);
    m_logAction = new QAction(QIcon::fromTheme(QStringLiteral("view-history")), i18nc("@action:inmenu Git", "Show Log…"), this);
    m_logAction->setObjectName(QStringLiteral("gitShowLog"));
    connect(m_logAction, &QAction::triggered, this, [this]() {
        QString root;
        QStringList chosen;
        {
            QMutexLocker locker(&m_mutex);
            root = m_root;
            chosen = m_chosen;
        }
        LogWindow::open(root, chosen, QApplication::activeWindow());
    });
    m_overviewAction = new QAction(QIcon::fromTheme(QStringLiteral("vcs-diff")), i18nc("@action:inmenu Git", "Check for Modifications…"), this);
    connect(m_overviewAction, &QAction::triggered, this, &GitPlugin::checkForModifications);
    m_newFileActions = new NewFileActions(this);
    m_lfsActions = new LfsActions(this);
    m_changeActions = new ChangeActions(this);
    m_stashMenu = std::make_unique<StashMenu>();
    m_stashMenu->menuAction()->setObjectName(QStringLiteral("gitStash"));
    m_gitMenu = std::make_unique<QMenu>(i18nc("@title:menu", "Git"));
    m_gitMenu->setIcon(QIcon::fromTheme(QStringLiteral("vcs-branch")));
    m_gitMenu->menuAction()->setObjectName(QStringLiteral("gitMenu"));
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
    QList<ChangeActions::Item> known;
    m_chosen.clear();
    bool rootChosen = false;
    bool ignored = false;
    for (const KFileItem &item : items) {
        const QString path = relativePath(item);
        rootChosen = rootChosen || path.isEmpty();
        const QString chosen = item.isDir() ? path + QLatin1Char('/') : path;
        m_chosen.append(chosen);
        if (path.isEmpty()) {
            continue;
        }
        const ItemVersion version = statusOf(item).versionOf(path, item.isDir());
        if (version == UnversionedVersion) {
            newFiles.append(chosen);
        } else if (version == IgnoredVersion) {
            ignored = true;
        } else {
            known.append({chosen, version});
            if (!item.isDir()) {
                versionedFiles.append(path);
            }
        }
    }
    if (rootChosen) {
        m_chosen.clear(); // all of it
    }
    if (rootChosen || ignored || !newFiles.isEmpty()) {
        known.clear(); // only for files that git knows, all of them
    }
    if (rootChosen) {
        // The root's own status; m_status can be the one of a folder below it.
        known.append({QStringLiteral("/"), m_statusOf.value(QDir::cleanPath(m_shownRoot), m_status).versionOf(QString(), true)});
    }
    m_overviewAction->setEnabled(!m_root.isEmpty());
    m_commitAction->setEnabled(!m_root.isEmpty() && !GitOperations::instance()->isRunning(m_root));

    // Everything but the commit in a submenu, in groups.
    m_gitMenu->clear();
    m_gitMenu->addAction(m_overviewAction);
    // The log of the one chosen file or folder, or of all.
    m_logAction->setEnabled(!m_root.isEmpty() && newFiles.isEmpty() && !ignored && m_chosen.size() <= 1);
    m_gitMenu->addAction(m_logAction);
    for (const QList<QAction *> &group : {m_changeActions->actionsFor(m_root, known),
                                          m_newFileActions->actionsFor(m_root, newFiles),
                                          m_lfsActions->actionsFor(m_root, newFiles, versionedFiles)}) {
        if (!group.isEmpty()) {
            m_gitMenu->addSeparator();
            m_gitMenu->addActions(group);
        }
    }
    if (rootChosen) {
        m_stashMenu->setRoot(m_root);
        m_stashMenu->menuAction()->setEnabled(!GitOperations::instance()->isRunning(m_root));
        m_gitMenu->addMenu(m_stashMenu.get());
    }
    return QList<QAction *>{m_commitAction, m_gitMenu->menuAction()};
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
