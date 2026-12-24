/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitoperations.h"

#include <KIO/JobTracker>
#include <KJobTrackerInterface>
#include <KLocalizedString>

#include <QDir>
#include <QMessageBox>
#include <QPointer>

namespace
{
void showError(const GitJob *job, QWidget *window)
{
    const QString name = QDir(job->root()).dirName();
    QString text;
    switch (job->operation()) {
    case GitJob::Operation::Fetch:
        text = i18nc("@info %1 is the folder name of a repository", "Fetching the remote changes of %1 failed.", name);
        break;
    case GitJob::Operation::Pull:
        text = i18nc("@info %1 is the folder name of a repository", "Pulling the remote changes into %1 failed.", name);
        break;
    case GitJob::Operation::Push:
        text = i18nc("@info %1 is the folder name of a repository", "Pushing %1 failed.", name);
        break;
    case GitJob::Operation::SwitchBranch:
        text = i18nc("@info %1 is the folder name of a repository", "Switching the branch of %1 failed.", name);
        break;
    case GitJob::Operation::DownloadLfs:
        text = i18nc("@info %1 is the folder name of a repository", "Downloading the Git LFS files of %1 failed.", name);
        break;
    }

    // Not exec(): the job ends whenever it wants, also while another dialog is open.
    auto *box = new QMessageBox(QMessageBox::Warning, i18nc("@title:window", "Git"), text, QMessageBox::Close, window);
    box->setObjectName(QStringLiteral("gitErrorBox"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setTextFormat(Qt::PlainText);
    const QStringList lines = job->errorText().split(QLatin1Char('\n'));
    constexpr int ShownLines = 15;
    box->setInformativeText(lines.mid(qMax(0, int(lines.size()) - ShownLines)).join(QLatin1Char('\n')));
    if (lines.size() > ShownLines) {
        box->setDetailedText(job->errorText());
    }
    box->open();
}
}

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
            showError(job, window);
        }
    });
    KIO::getJobTracker()->registerJob(job);
    job->start();
    Q_EMIT runningChanged(root);
    return job;
}

#include "moc_gitoperations.cpp"
