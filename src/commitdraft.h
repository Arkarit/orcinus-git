/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_COMMITDRAFT_H
#define ORCINUSGIT_COMMITDRAFT_H

#include "repositorymonitor.h"

#include <QFutureWatcher>
#include <QObject>
#include <QSet>
#include <QTimer>

/**
 * The next commit of a working tree: its changed files with their check boxes, and the message.
 *
 * There is one for each working tree, and it lives as long as the program. The commit window and
 * the panels of all main windows show the same one, so what is started in one can be finished in
 * another. The message is also kept when the program ends.
 *
 * All changes are checked, files that are not versioned yet are not; checking one adds it. The user
 * does not need to know what "staged" means. If only a part of a file was staged in a terminal, the
 * file is partially checked and just that part is committed. While a merge is in progress, all that
 * is staged belongs to the commit, and checking a file with conflicts marks them as resolved.
 */
class CommitDraft : public QObject
{
    Q_OBJECT

public:
    /// @param root The working tree as git reports it.
    static CommitDraft *of(const QString &root);
    ~CommitDraft() override;

    QString root() const;
    /// Files are read while somebody watches, and then kept up to date.
    void setWatched(QObject *viewer, bool watched);
    /// Reads the state now and waits for it.
    void readNow();
    /// Reads the state in the background, if somebody watches.
    void update();

    /// The state that was read last.
    const RepositoryMonitor::Data &data() const;
    /// The changed files in the order of their paths.
    const QList<GitStatus::Entry> &entries() const;
    const GitStatus::Entry *entry(const QString &path) const;

    Qt::CheckState checkState(const QString &path) const;
    /// The choice of the user. It stays until the file is committed or becomes another kind of change.
    void setCheckState(const QString &path, Qt::CheckState state);
    bool isLocked(const QString &path) const;
    QString note(const QString &path) const;
    /// The paths that are checked, also partially.
    QStringList checkedPaths() const;
    /**
     * Checks only these files, and the changes below these folders. Without any, all changes are
     * checked again if the last call had some; otherwise nothing changes.
     */
    void choose(const QStringList &paths);
    QStringList chosen() const;

    /// Files that were changed, and checked, while the message was being written.
    QStringList newChanges() const;
    void uncheckNewChanges();

    QString message() const;
    void setMessage(const QString &message);
    /// The messages of the last commits made here, the newest first.
    QStringList recentMessages() const;
    bool canAmend() const;
    bool amend() const;
    void setAmend(bool amend);

    bool canCommit() const;
    bool isCommitting() const;
    /// Why the commit is not possible or has failed, or a warning; may be empty.
    QString problem() const;
    /// Whether problem() is an error (the commit failed, Git LFS or conflict markers refused it)
    /// rather than a reason to wait or a warning.
    bool problemIsError() const;
    /// Why a checked file cannot go to Git LFS, as it should; then the commit is not possible.
    QString lfsProblem() const;
    /// What will go wrong with the checked files when they are pushed, or for others; the commit is possible.
    QString lfsHint() const;
    /// The largest checked file that should rather go to Git LFS, by the limit in the settings; may be empty.
    QString largeFile() const;
    /// What largeFile() means; the commit is possible.
    QString largeFileHint() const;
    /// Whether storeLargeFileInLfs() can work.
    bool canStoreInLfs() const;
    /// Gives largeFile(), and all others of its type, to Git LFS.
    void storeLargeFileInLfs();
    /// Whether setUpLfs() solves lfsProblem().
    bool canSetUpLfs() const;
    void setUpLfs();
    /// What was committed last, until the next message is written or the commit is pushed.
    QString summary() const;
    /// Commits in a worker thread; then committed(), or changed() with a problem().
    void commit();

Q_SIGNALS:
    /// The files were read again: entries() and the check states are new.
    void filesRead();
    /// After filesRead(), when no newer state is being read already.
    void updated();
    void checkStateChanged(const QString &path);
    void messageChanged();
    /// Anything else: problem(), canCommit(), newChanges()…
    void changed();
    void committed(const QString &summary);
    /// Git refused the commit; @p error is its message.
    void commitFailed(const QString &error);

private:
    struct File {
        Qt::CheckState state = Qt::Unchecked;
        bool byUser = false;
        bool locked = false;
        QString note;
    };

    explicit CommitDraft(const QString &root);
    void apply(const RepositoryMonitor::Data &data);
    /// The check state a file has as long as the user does not change it.
    File defaultFor(const GitStatus::Entry &entry) const;
    void setState(const QString &path, Qt::CheckState state, bool byUser);
    void replaceMessage(const QString &message);
    void saveMessage();
    QString obstacle() const;
    QStringList largeFiles() const;
    /// @return Whether the chosen state of the file exists only in git's index, not as a file.
    bool isFromIndex(const GitStatus::Entry &entry, Qt::CheckState state) const;
    void finished(const QString &error);

    const QString m_root;
    RepositoryMonitor m_monitor;
    QSet<QObject *> m_viewers;
    RepositoryMonitor::Data m_data;
    bool m_read = false;
    QList<GitStatus::Entry> m_entries;
    QHash<QString, qsizetype> m_positions; ///< in m_entries
    QHash<QString, File> m_files;
    QStringList m_chosen;
    QStringList m_newChanges;

    QString m_message;
    QString m_preparedMessage; ///< by git for the operation in progress
    QString m_messageBeforeAmend;
    bool m_amend = false;
    QTimer m_saveTimer;

    QFutureWatcher<QString> m_commit;
    QStringList m_committing; ///< the paths of the running commit
    QString m_error; ///< of the last attempt
    QString m_summaryOfCommit; ///< of the running one
    QString m_summary;
};

#endif
