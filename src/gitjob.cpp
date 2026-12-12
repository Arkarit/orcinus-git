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
    m_process.setProcessEnvironment(environment);

    // A session of its own: ssh cannot ask for a password in the terminal the file manager was
    // started from (it uses SSH_ASKPASS instead), and cancelling reaches git's helpers as well.
    QProcess::UnixProcessParameters parameters;
    parameters.flags = QProcess::UnixProcessFlag::CreateNewSession;
    m_process.setUnixProcessParameters(parameters);

    connect(&m_process, &QProcess::readyReadStandardError, this, &GitJob::readProgress);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, [this]() {
        m_output += m_process.readAllStandardOutput();
    });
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
    }
    arguments << QStringLiteral("--progress") << m_extraArguments;

    // Not from start() itself: a job tracker may be registered after it.
    QTimer::singleShot(0, this, [this, title, arguments]() {
        Q_EMIT description(this, title, {i18nc("@label", "Repository"), m_root});
        m_process.start(QStringLiteral("git"), arguments);
    });
}

void GitJob::readProgress()
{
    m_pending += m_process.readAllStandardError();

    // Progress lines end with a carriage return, e.g. "Receiving objects:  45% (9/20)\r".
    static const QRegularExpression progress(QStringLiteral("^(?:remote: )?([^:]+):\\s+(\\d{1,3})% \\(\\d+/\\d+\\)"));
    qsizetype start = 0;
    for (qsizetype i = 0; i < m_pending.size(); ++i) {
        if (m_pending.at(i) != '\r' && m_pending.at(i) != '\n') {
            continue;
        }
        const QString line = QString::fromUtf8(m_pending.mid(start, i - start)).trimmed();
        start = i + 1;
        const QRegularExpressionMatch match = progress.match(line);
        if (match.hasMatch()) {
            Q_EMIT infoMessage(this, match.captured(1));
            setPercent(qMin(match.captured(2).toULong(), 100UL));
        } else if (!line.isEmpty()) {
            m_messages.append(line);
        }
    }
    m_pending.remove(0, start);
}

void GitJob::processFinished(int exitCode, QProcess::ExitStatus status)
{
    m_pending += '\n';
    readProgress();
    m_output += m_process.readAllStandardOutput();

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
        // Git's messages are not translated (LC_ALL=C).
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
    }
    return QString();
}

#include "moc_gitjob.cpp"
