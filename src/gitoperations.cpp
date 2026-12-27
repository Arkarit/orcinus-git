/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitoperations.h"

#include "giterrordialog.h"

#include <KIO/JobTracker>
#include <KJobTrackerInterface>
#include <KLocalizedString>

#include <QPointer>

GitOperations *GitOperations::instance()
{
    static GitOperations operations;
    return &operations;
}

bool GitOperations::isRunning(const QString &root) const
{
    return m_jobs.contains(root);
}

GitJob *GitOperations::job(const QString &root) const
{
    return m_jobs.value(root);
}

void GitOperations::notifyChanged(const QString &root, const QString &message)
{
    Q_EMIT repositoryChanged(root, message);
}

void GitOperations::notifyStatusRead(const QString &root)
{
    Q_EMIT statusRead(root);
}

GitJob *GitOperations::start(GitJob::Operation operation, const QString &root, const QStringList &extraArguments, QWidget *window)
{
    if (isRunning(root)) {
        return nullptr;
    }
    auto *job = new GitJob(operation, root, extraArguments);
    m_jobs.insert(root, job);
    // finished() and not result(): also when the job was cancelled.
    connect(job, &KJob::finished, this, [this, job, root, window = QPointer<QWidget>(window)]() {
        m_jobs.remove(root);
        Q_EMIT runningChanged(root);
        Q_EMIT repositoryChanged(root, job->error() ? QString() : job->successMessage());
        if (!job->error()) {
            Q_EMIT jobSucceeded(root, job->successMessage());
        }
        if (job->error() && job->error() != KJob::KilledJobError) {
            GitErrorDialog::show(job->operation(), root, job->errorText(), window, job->extraArguments());
        }
    });
    KIO::getJobTracker()->registerJob(job);
    job->start();
    Q_EMIT runningChanged(root);
    return job;
}

#include "moc_gitoperations.cpp"
