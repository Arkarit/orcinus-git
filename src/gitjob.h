/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITJOB_H
#define ORCINUSGIT_GITJOB_H

#include <KJob>

#include <QByteArray>
#include <QProcess>

/**
 * Runs one git command that takes its time (fetch, pull, push, switching the branch) without blocking.
 *
 * Reports git's progress, can be cancelled, and on failure has git's whole output as
 * errorText(): pull reports conflicts on the standard output, everything else on the error
 * output.
 */
class GitJob : public KJob
{
    Q_OBJECT

public:
    enum class Operation {
        Fetch,
        Pull,
        Push,
        SwitchBranch, ///< also creates one, with --create
        DownloadLfs, ///< the content of files that are only pointers; Git LFS has to be set up
        Stash, ///< "git stash push" of all changes; extraArguments e.g. --include-untracked, --message and the name
        ApplyStash, ///< "git stash apply"; extraArguments: the commit of GitRepository::Stash
        PopStash, ///< the same, and deletes the stash unless it conflicts
        Merge, ///< extraArguments: options, then the branch as the last one
        RevertCommit, ///< a new commit that undoes one; extraArguments: its hash
    };

    /**
     * @param root The root of the working tree.
     * @param extraArguments Are added to the command, e.g. the remote and the branch to push,
     *        for SwitchBranch the branch as the last one.
     */
    GitJob(Operation operation, const QString &root, const QStringList &extraArguments = {}, QObject *parent = nullptr);
    ~GitJob() override;

    void start() override;

    Operation operation() const;
    QString root() const;
    QStringList extraArguments() const;

    /// @return A sentence about what was done, once the job has succeeded.
    QString successMessage() const;

protected:
    bool doKill() override;

private:
    void readProgress();
    void readOutput();
    /// @return Whether @p line only reported progress.
    bool reportProgress(const QString &line);
    void processFinished(int exitCode, QProcess::ExitStatus status);

    const Operation m_operation;
    const QString m_root;
    const QStringList m_extraArguments;
    QProcess m_process;
    QByteArray m_output; ///< the standard output without the progress of Git LFS
    QByteArray m_pendingOutput; ///< its incomplete last line
    QStringList m_messages; ///< the lines of the error output without the progress
    QByteArray m_pending; ///< the incomplete last line of the error output
};

#endif
