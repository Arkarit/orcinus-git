/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_REPOSITORYMONITOR_H
#define ORCINUSGIT_REPOSITORYMONITOR_H

#include "gitrepository.h"

#include <QFutureWatcher>
#include <QTimer>

#include <functional>
#include <memory>

class KDirWatch;

/**
 * Reads the state of a working tree in a worker thread, and again when it may have changed: after
 * operations of this plugin, after git commands in a terminal, when a view reads the states of
 * its items, and when the user comes back to the application.
 */
class RepositoryMonitor : public QObject
{
    Q_OBJECT

public:
    struct Data {
        QString root;
        GitStatus status;
        QList<GitRepository::Commit> commits;
        GitRepository::Pending pending = GitRepository::Pending::None;
        QString gitDirectory;
        QString commonDirectory;
        bool lastCommitPublished = false; ///< on a remote repository, as far as known here
        GitRepository::LfsFiles lfs; ///< among the changed files
        QHash<QString, qint64> largeFiles; ///< the other changed files from 1 MiB on, with their sizes
        int missingLfsFiles = 0; ///< see GitRepository::missingLfsFiles()
        bool lockable = false; ///< see GitRepository::hasLockableFiles()
        bool lfsInstalled = false; ///< only determined if there are large files
        QString preparedMessage; ///< see GitRepository::preparedMessage()
    };

    explicit RepositoryMonitor(QObject *parent = nullptr);
    ~RepositoryMonitor() override;

    /// Reads the working tree @p root, if active.
    void setRoot(const QString &root);
    QString root() const;
    /// Only an active monitor does anything. Off at first.
    void setActive(bool active);
    /// The last commits to read, none at first.
    void setCommitCount(int count);
    void setIgnoredIncluded(bool included);
    /// Folders with only new files as one entry (the default), or their files. With very many new
    /// files it is always the folders.
    void setNewFolders(GitRepository::NewFolders newFolders);
    /// Reads the state and waits for it, also if not active.
    Data read() const;

    /// Reads the state now.
    void update();

Q_SIGNALS:
    void dataRead(const RepositoryMonitor::Data &data);
    /// After dataRead(), when no newer state is being read already.
    void updated();

private:
    std::function<Data()> reader() const;
    void scheduleUpdate();
    void watch(const Data &data);

    QString m_root;
    bool m_active = false;
    int m_commitCount = 0;
    bool m_ignoredIncluded = false;
    GitRepository::NewFolders m_newFolders = GitRepository::NewFolders::AsWhole;
    bool m_updateAgain = false; ///< something changed while the worker was reading
    QTimer m_updateTimer;
    QFutureWatcher<Data> m_reader;
    std::unique_ptr<KDirWatch> m_watch;
    QString m_watched; ///< the root the watch is for
};

#endif
