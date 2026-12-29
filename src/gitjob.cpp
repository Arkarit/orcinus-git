/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitjob.h"

#include "gitrepository.h"

#include <KLocalizedString>

#include <QDir>
#include <QRegularExpression>
#include <QTimer>

#include <csignal>

GitJob::GitJob(Operation operation, const QString &root, const QStringList &extraArguments, QObject *parent)
    : KJob(parent)
    , m_operation(operation)
    , m_root(root)
    , m_extraArguments(extraArguments)
{
    setCapabilities(Killable);
    GitRepository::setUpProcess(&m_process, root);
    m_process.setStandardInputFile(QProcess::nullDevice());

    // A merge must not wait for an editor that nobody sees.
    QProcessEnvironment environment = m_process.processEnvironment();
    environment.insert(QStringLiteral("GIT_MERGE_AUTOEDIT"), QStringLiteral("no"));
    // Otherwise git-lfs is silent without a terminal, and gigabytes look stuck.
    environment.insert(QStringLiteral("GIT_LFS_FORCE_PROGRESS"), QStringLiteral("1"));
    m_process.setProcessEnvironment(environment);

    // A session of its own: ssh cannot ask for a password in the terminal the file manager was
    // started from (it uses SSH_ASKPASS instead), and cancelling reaches git's helpers as well.
    QProcess::UnixProcessParameters parameters;
    parameters.flags = QProcess::UnixProcessFlag::CreateNewSession;
    m_process.setUnixProcessParameters(parameters);

    connect(&m_process, &QProcess::readyReadStandardError, this, &GitJob::readProgress);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &GitJob::readOutput);
    connect(&m_process, &QProcess::finished, this, &GitJob::processFinished);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            setError(UserDefinedError);
            setErrorText(i18nc("@info", "Git could not be started: %1", m_process.errorString()));
            emitResult();
        }
    });
}

GitJob::~GitJob() = default;

GitJob::Operation GitJob::operation() const
{
    return m_operation;
}

QString GitJob::root() const
{
    return m_root;
}

QStringList GitJob::extraArguments() const
{
    return m_extraArguments;
}

void GitJob::start()
{
    QStringList arguments;
    QString title;
    switch (m_operation) {
    case Operation::Fetch:
        title = i18nc("@title job", "Git Fetch");
        arguments << QStringLiteral("fetch");
        break;
    case Operation::Pull:
        title = i18nc("@title job", "Git Pull");
        arguments << QStringLiteral("pull");
        break;
    case Operation::Push:
        title = i18nc("@title job", "Git Push");
        arguments << QStringLiteral("push");
        break;
    case Operation::SwitchBranch:
        title = i18nc("@title job", "Git Branch Switch");
        arguments << QStringLiteral("switch");
        break;
    case Operation::DownloadLfs:
        title = i18nc("@title job", "Git LFS Download");
        arguments << QStringLiteral("lfs") << QStringLiteral("pull");
        break;
    case Operation::Stash:
        title = i18nc("@title job", "Git Stash");
        arguments << QStringLiteral("stash") << QStringLiteral("push");
        break;
    case Operation::ApplyStash:
        title = i18nc("@title job", "Git Apply Stash");
        arguments << QStringLiteral("stash") << QStringLiteral("apply");
        break;
    case Operation::PopStash:
        title = i18nc("@title job", "Git Apply Stash");
        arguments << QStringLiteral("stash") << QStringLiteral("pop");
        break;
    case Operation::Merge:
        title = i18nc("@title job", "Git Merge");
        arguments << QStringLiteral("merge");
        break;
    case Operation::RevertCommit:
        title = i18nc("@title job", "Git Revert Commit");
        arguments << QStringLiteral("revert") << QStringLiteral("--no-edit");
        break;
    }
    switch (m_operation) {
    case Operation::Fetch:
    case Operation::Pull:
    case Operation::Push:
    case Operation::SwitchBranch:
    case Operation::Merge:
        arguments << QStringLiteral("--progress");
        break;
    default:
        break;
    }
    if (m_operation == Operation::ApplyStash || m_operation == Operation::PopStash) {
        // Git numbers the stashes anew with each one.
        const QString ref = GitRepository(m_root).stashRef(m_extraArguments.value(0));
        if (ref.isEmpty()) {
            QTimer::singleShot(0, this, [this]() {
                setError(UserDefinedError);
                setErrorText(i18nc("@info", "This stash does not exist any more."));
                emitResult();
            });
            return;
        }
        arguments << ref;
    } else {
        arguments << m_extraArguments;
    }

    // Not from start() itself: a job tracker may be registered after it.
    QTimer::singleShot(0, this, [this, title, arguments]() {
        Q_EMIT description(this, title, {i18nc("@label", "Repository"), m_root});
        m_process.start(QStringLiteral("git"), arguments);
    });
}

bool GitJob::reportProgress(const QString &line)
{
    // "Receiving objects:  45% (9/20)", or "Uploading LFS objects:  33% (1/3), 120 MB | 5.0 MB/s"
    static const QRegularExpression progress(QStringLiteral("^(?:remote: )?([^:]+):\\s+(\\d{1,3})% \\(\\d+/\\d+\\)(?:, ([^,]+))?"));
    const QRegularExpressionMatch match = progress.match(line);
    if (!match.hasMatch()) {
        return false;
    }
    QString text = match.captured(1);
    if (text.contains(QLatin1String("LFS")) && !match.captured(3).isEmpty()) {
        text += QLatin1String(", ") + match.captured(3).trimmed(); // the amount and the speed
    }
    Q_EMIT infoMessage(this, text);
    setPercent(qMin(match.captured(2).toULong(), 100UL));
    return true;
}

void GitJob::readOutput()
{
    // Git LFS writes its progress here and not to the error output.
    m_pendingOutput += m_process.readAllStandardOutput();
    qsizetype start = 0;
    for (qsizetype i = 0; i < m_pendingOutput.size(); ++i) {
        if (m_pendingOutput.at(i) != '\r' && m_pendingOutput.at(i) != '\n') {
            continue;
        }
        const QByteArray line = m_pendingOutput.mid(start, i + 1 - start);
        start = i + 1;
        if (!reportProgress(QString::fromUtf8(line).trimmed())) {
            m_output += line;
        }
    }
    m_pendingOutput.remove(0, start);
}

void GitJob::readProgress()
{
    m_pending += m_process.readAllStandardError();

    // Progress lines end with a carriage return.
    qsizetype start = 0;
    for (qsizetype i = 0; i < m_pending.size(); ++i) {
        if (m_pending.at(i) != '\r' && m_pending.at(i) != '\n') {
            continue;
        }
        const QString line = QString::fromUtf8(m_pending.mid(start, i - start)).trimmed();
        start = i + 1;
        if (!reportProgress(line) && !line.isEmpty()) {
            m_messages.append(line);
        }
    }
    m_pending.remove(0, start);
}

void GitJob::processFinished(int exitCode, QProcess::ExitStatus status)
{
    m_pending += '\n';
    readProgress();
    m_pendingOutput += m_process.readAllStandardOutput() + '\n';
    readOutput();

    if (status != QProcess::NormalExit || exitCode != 0) {
        setError(UserDefinedError);
        QStringList text = m_messages;
        const QString output = QString::fromUtf8(m_output).trimmed();
        if (!output.isEmpty()) {
            text.append(output);
        }
        if (text.isEmpty()) {
            text.append(i18nc("@info", "Git failed (exit code %1).", exitCode));
        }
        setErrorText(text.join(QLatin1Char('\n')));
    }
    emitResult();
}

bool GitJob::doKill()
{
    disconnect(&m_process, nullptr, this, nullptr);
    if (m_process.state() == QProcess::NotRunning) {
        return true;
    }
    if (m_process.state() == QProcess::Starting) {
        m_process.waitForStarted();
    }
    // The process leads its own group (see the constructor). With SIGTERM git removes its lock
    // files; only if it does not end, it is killed.
    const auto group = static_cast<pid_t>(m_process.processId());
    if (group > 0) {
        ::kill(-group, SIGTERM);
        if (!m_process.waitForFinished(3000)) {
            ::kill(-group, SIGKILL);
            m_process.waitForFinished(1000);
        }
    }
    return true;
}

QString GitJob::successMessage() const
{
    const QString name = QDir(m_root).dirName();
    switch (m_operation) {
    case Operation::Fetch:
        return i18nc("@info:status %1 is the folder name of a repository", "Fetched the remote changes of %1.", name);
    case Operation::Pull:
        // Git's messages are not translated (LC_ALL=C.UTF-8).
        if (m_output.contains("Already up to date.")) {
            return i18nc("@info:status %1 is the folder name of a repository", "%1 is already up to date.", name);
        }
        return i18nc("@info:status %1 is the folder name of a repository", "Pulled the remote changes into %1.", name);
    case Operation::Push:
        if (m_messages.contains(QLatin1String("Everything up-to-date"))) {
            return i18nc("@info:status %1 is the folder name of a repository", "%1 has nothing to push.", name);
        }
        return i18nc("@info:status %1 is the folder name of a repository", "Pushed %1.", name);
    case Operation::SwitchBranch:
        return i18nc("@info:status %1 is the folder name of a repository, %2 a branch",
                     "%1 is now on the branch %2.",
                     name,
                     GitRepository(m_root).currentBranch());
    case Operation::DownloadLfs:
        return i18nc("@info:status %1 is the folder name of a repository", "Downloaded the Git LFS files of %1.", name);
    case Operation::Stash:
        if (m_output.contains("No local changes to save")) {
            return i18nc("@info:status %1 is the folder name of a repository", "%1 has no changes to stash.", name);
        }
        return i18nc("@info:status %1 is the folder name of a repository", "Stashed the changes of %1.", name);
    case Operation::ApplyStash:
        return i18nc("@info:status %1 is the folder name of a repository", "The stashed changes are back in %1. The stash is kept.", name);
    case Operation::PopStash:
        return i18nc("@info:status %1 is the folder name of a repository", "The stashed changes are back in %1.", name);
    case Operation::Merge: {
        const QString branch = m_extraArguments.value(m_extraArguments.size() - 1);
        if (m_output.contains("Already up to date.")) {
            return i18nc("@info:status %1 is a branch", "Nothing to merge: %1 brings no new commits.", branch);
        }
        if (m_extraArguments.contains(QLatin1String("--squash"))) {
            return i18nc("@info:status %1 is a branch", "The changes of %1 are in the files now. Commit them as one commit.", branch);
        }
        return i18nc("@info:status %1 is a branch, %2 another one", "Merged %1 into %2.", branch, GitRepository(m_root).currentBranch());
    }
    case Operation::RevertCommit:
        return i18nc("@info:status %1 is a commit hash", "A new commit undoes the commit %1.", m_extraArguments.value(0).left(10));
    }
    return QString();
}

#include "moc_gitjob.cpp"
