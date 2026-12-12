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
 * The fetch, pull and push jobs of the whole process: at most one per working tree, whichever
 * window started it. Connects the window plugin with the version control plugins, so that all
 * views that show the working tree are refreshed.
 */
class GitOperations : public QObject
{
    Q_OBJECT

public:
    static GitOperations *instance();

    bool isRunning(const QString &root) const;

    /**
     * Starts a job with progress and cancel in the desktop's job list. When it fails, git's
     * output is shown in a dialog of @p window.
     * @return The job, or nullptr if one is already running for @p root.
     */
    GitJob *start(GitJob::Operation operation, const QString &root, const QStringList &extraArguments, QWidget *window);

Q_SIGNALS:
    /// A job was started or has ended.
    void runningChanged(const QString &root);

    /**
     * A job has ended, so the working tree may have changed, also if it failed or was cancelled.
     * @param message What was done, empty if it did not succeed.
     */
    void repositoryChanged(const QString &root, const QString &message);

private:
    GitOperations() = default;

    QHash<QString, GitJob *> m_jobs; ///< by the root of the working tree
};

#endif
