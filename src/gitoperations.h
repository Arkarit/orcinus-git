/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITOPERATIONS_H
#define ORCINUSGIT_GITOPERATIONS_H

#include "gitjob.h"

#include <QHash>
#include <QObject>

class QWidget;

/**
 * The jobs (fetch, pull, push, switching the branch) of the whole process: at most one per working tree, whichever
 * window started it. Connects the window plugin with the version control plugins, so that all
 * views that show the working tree are refreshed.
 */
class GitOperations : public QObject
{
    Q_OBJECT

public:
    static GitOperations *instance();

    bool isRunning(const QString &root) const;

    /// @return The job running for @p root, or nullptr.
    GitJob *job(const QString &root) const;

    /**
     * Starts a job with progress and cancel in the desktop's job list. When it fails, git's
     * output is shown in a dialog of @p window.
     * @return The job, or nullptr if one is already running for @p root.
     */
    GitJob *start(GitJob::Operation operation, const QString &root, const QStringList &extraArguments, QWidget *window);

    /// Tells the views and panels about a change that was not made by a job, e.g. a commit.
    void notifyChanged(const QString &root, const QString &message);

    /// Is called by the version control plugin, from any thread, see statusRead().
    void notifyStatusRead(const QString &root);

Q_SIGNALS:
    /// A job was started or has ended.
    void runningChanged(const QString &root);

    /**
     * A job has ended, so the working tree may have changed, also if it failed or was cancelled.
     * @param message What was done, empty if it did not succeed.
     */
    void repositoryChanged(const QString &root, const QString &message);

    /// A job (fetch, pull, push, switch, LFS download) has succeeded; @p message says what it did.
    void jobSucceeded(const QString &root, const QString &message);

    /// A view has read the states of its items again, usually because a file has changed.
    /// Emitted from a worker thread.
    void statusRead(const QString &root);

private:
    GitOperations() = default;

    QHash<QString, GitJob *> m_jobs; ///< by the root of the working tree
};

#endif
