/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "repositorymonitor.h"

#include "gitoperations.h"

#include <KDirWatch>

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSet>
#include <QtConcurrent>

RepositoryMonitor::RepositoryMonitor(QObject *parent)
    : QObject(parent)
{
    m_updateTimer.setSingleShot(true);
    m_updateTimer.setInterval(200);
    connect(&m_updateTimer, &QTimer::timeout, this, &RepositoryMonitor::update);
    connect(&m_reader, &QFutureWatcher<Data>::finished, this, [this]() {
        const Data data = m_reader.result();
        const bool current = m_active && data.root == m_root;
        if (current) {
            watch(data);
            Q_EMIT dataRead(data);
        }
        if (m_updateAgain) {
            m_updateAgain = false;
            update();
        } else if (current) {
            Q_EMIT updated();
        }
    });

    // Changes of files in the working tree: the view that shows them asks for their states, and
    // files elsewhere are usually edited in another application.
    const auto changed = [this](const QString &root) {
        if (root == m_root) {
            scheduleUpdate();
        }
    };
    connect(GitOperations::instance(), &GitOperations::repositoryChanged, this, changed);
    connect(GitOperations::instance(), &GitOperations::statusRead, this, changed, Qt::QueuedConnection);
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) {
            scheduleUpdate();
        }
    });
}

RepositoryMonitor::~RepositoryMonitor()
{
    // The reader only uses its own copy of the path, so it may finish on its own.
    m_reader.disconnect(this);
}

void RepositoryMonitor::setRoot(const QString &root)
{
    m_root = root;
    update();
}

QString RepositoryMonitor::root() const
{
    return m_root;
}

void RepositoryMonitor::setActive(bool active)
{
    m_active = active;
    if (active) {
        update();
    } else {
        m_updateTimer.stop();
        m_watch.reset();
        m_watched.clear();
    }
}

void RepositoryMonitor::setCommitCount(int count)
{
    m_commitCount = count;
}

void RepositoryMonitor::setIgnoredIncluded(bool included)
{
    m_ignoredIncluded = included;
}

void RepositoryMonitor::scheduleUpdate()
{
    if (m_active) {
        m_updateTimer.start();
    }
}

void RepositoryMonitor::update()
{
    m_updateTimer.stop();
    if (!m_active) {
        return;
    }
    if (m_root.isEmpty()) {
        m_watch.reset();
        m_watched.clear();
        return;
    }
    if (m_reader.isRunning()) {
        m_updateAgain = true;
        return;
    }
    m_reader.setFuture(QtConcurrent::run(reader()));
}

void RepositoryMonitor::setNewFolders(GitRepository::NewFolders newFolders)
{
    m_newFolders = newFolders;
}

RepositoryMonitor::Data RepositoryMonitor::read() const
{
    return reader()();
}

std::function<RepositoryMonitor::Data()> RepositoryMonitor::reader() const
{
    return [root = m_root, commitCount = m_commitCount, ignored = m_ignoredIncluded, newFolders = m_newFolders]() -> Data {
        const GitRepository repository(root);
        const auto withIgnored = ignored ? GitRepository::Ignored::Included : GitRepository::Ignored::LeftOut;
        GitStatus status = repository.changes(newFolders, withIgnored);
        constexpr int ManyNewFiles = 2000; // e.g. a build folder that is not ignored yet
        if (newFolders == GitRepository::NewFolders::WithFiles && status.entries().size() > ManyNewFiles) {
            status = repository.changes(GitRepository::NewFolders::AsWhole, withIgnored);
        }
        QStringList changedFiles;
        const QList<GitStatus::Entry> entries = status.entries();
        for (const GitStatus::Entry &entry : entries) {
            if (entry.version != KVersionControlPlugin::RemovedVersion && entry.version != KVersionControlPlugin::IgnoredVersion) {
                changedFiles.append(entry.path);
            }
        }
        const GitRepository::LfsFiles lfs = repository.lfsFiles(changedFiles);
        const QSet<QString> lfsPaths(lfs.paths.cbegin(), lfs.paths.cend());
        QHash<QString, qint64> largeFiles;
        for (const QString &path : std::as_const(changedFiles)) {
            const QFileInfo info(QDir(root).filePath(path));
            if (!lfsPaths.contains(path) && info.isFile() && !info.isSymLink() && info.size() >= 1024 * 1024) {
                largeFiles.insert(path, info.size());
            }
        }
        const bool lfsInstalled = !largeFiles.isEmpty() && repository.lfsState() != GitRepository::LfsState::NotInstalled;
        const GitRepository::Pending pending = repository.pending();
        return {root,
                status,
                commitCount > 0 ? repository.log(commitCount) : QList<GitRepository::Commit>(),
                pending,
                repository.gitDirectory(),
                repository.commonDirectory(),
                repository.isLastCommitPublished(),
                lfs,
                largeFiles,
                repository.missingLfsFiles(),
                repository.hasLockableFiles(),
                lfsInstalled,
                pending == GitRepository::Pending::None ? QString() : repository.preparedMessage()};
    };
}

void RepositoryMonitor::watch(const Data &data)
{
    if (m_watched == data.root || data.gitDirectory.isEmpty()) {
        return;
    }
    m_watched = data.root;
    m_watch = std::make_unique<KDirWatch>();
    // HEAD, index, MERGE_HEAD…: git replaces these files, so watch the folder. Our own "git
    // status" does not write the index (GIT_OPTIONAL_LOCKS=0), otherwise this would not end.
    m_watch->addDir(data.gitDirectory);
    if (data.commonDirectory != data.gitDirectory) {
        m_watch->addDir(data.commonDirectory);
    }
    m_watch->addDir(data.commonDirectory + QLatin1String("/refs"), KDirWatch::WatchSubDirs);
    connect(m_watch.get(), &KDirWatch::dirty, this, &RepositoryMonitor::scheduleUpdate);
    connect(m_watch.get(), &KDirWatch::created, this, &RepositoryMonitor::scheduleUpdate);
    connect(m_watch.get(), &KDirWatch::deleted, this, &RepositoryMonitor::scheduleUpdate);
}

#include "moc_repositorymonitor.cpp"
