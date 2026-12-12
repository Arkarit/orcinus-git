/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitrepository.h"

#include <KLocalizedString>

#include <QDir>
#include <QFileInfo>
#include <QProcess>

#include <memory>

namespace
{
constexpr int Timeout = 60 * 1000;

std::unique_ptr<QProcess> createGit(const QString &workingDirectory)
{
    auto process = std::make_unique<QProcess>();
    process->setProgram(QStringLiteral("git"));
    GitRepository::setUpProcess(process.get(), workingDirectory);
    return process;
}
}

void GitRepository::setUpProcess(QProcess *process, const QString &workingDirectory)
{
    process->setWorkingDirectory(workingDirectory);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    // Messages that are parsed or shown as they are; no pager, no prompts.
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    environment.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    environment.insert(QStringLiteral("GIT_OPTIONAL_LOCKS"), QStringLiteral("0"));
    process->setProcessEnvironment(environment);
}

QString GitRepository::findRoot(const QString &directory)
{
    // Like git itself: the nearest folder upwards with a .git folder or file (worktrees,
    // submodules).
    QDir dir(directory);
    do {
        if (QFileInfo::exists(dir.filePath(QStringLiteral(".git")))) {
            return dir.absolutePath();
        }
    } while (dir.cdUp());
    return QString();
}

GitRepository::GitRepository(const QString &root)
    : m_root(root)
{
}

QString GitRepository::topLevel(const QString &directory)
{
    const std::unique_ptr<QProcess> process = createGit(directory);
    process->setArguments({QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel")});
    process->start();
    if (!process->waitForFinished(Timeout) || process->exitStatus() != QProcess::NormalExit || process->exitCode() != 0) {
        return QString();
    }
    return QString::fromUtf8(process->readAllStandardOutput()).trimmed();
}

QString GitRepository::root() const
{
    return m_root;
}

GitRepository::Result GitRepository::run(const QStringList &arguments, const QByteArray &input) const
{
    const std::unique_ptr<QProcess> process = createGit(m_root);
    process->setArguments(arguments);
    process->start();
    Result result;
    if (!process->waitForStarted(Timeout)) {
        result.error = i18nc("@info", "Git could not be started: %1", process->errorString());
        return result;
    }
    if (!input.isEmpty()) {
        process->write(input);
    }
    process->closeWriteChannel();
    if (!process->waitForFinished(Timeout)) {
        process->kill();
        process->waitForFinished();
        result.error = i18nc("@info", "Git did not finish in time.");
        return result;
    }
    result.output = process->readAllStandardOutput();
    result.ok = process->exitStatus() == QProcess::NormalExit && process->exitCode() == 0;
    if (!result.ok) {
        result.error = QString::fromUtf8(process->readAllStandardError()).trimmed();
        if (result.error.isEmpty()) {
            result.error = i18nc("@info", "Git failed (exit code %1).", process->exitCode());
        }
    }
    return result;
}

GitStatus GitRepository::status(const QString &directory) const
{
    QStringList arguments{QStringLiteral("status"), QStringLiteral("--porcelain=v2"), QStringLiteral("-z"), QStringLiteral("--ignored")};
    if (!directory.isEmpty()) {
        arguments << QStringLiteral("--") << directory;
    }
    const Result result = run(arguments);
    return result.ok ? GitStatus::parse(result.output) : GitStatus();
}

QString GitRepository::currentBranch() const
{
    const Result result = run({QStringLiteral("branch"), QStringLiteral("--show-current")});
    return result.ok ? QString::fromUtf8(result.output).trimmed() : QString();
}

QString GitRepository::config(const QString &key) const
{
    const Result result = run({QStringLiteral("config"), QStringLiteral("--get"), key});
    return result.ok ? QString::fromUtf8(result.output).trimmed() : QString();
}

bool GitRepository::pushNeedsUpstream() const
{
    if (currentBranch().isEmpty()) {
        return false; // detached: git explains what to do
    }
    if (run({QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("--quiet"), QStringLiteral("@{upstream}")}).ok) {
        return false;
    }
    // Settings with which git pushes a new branch without asking.
    const QString pushDefault = config(QStringLiteral("push.default"));
    const Result autoSetup = run({QStringLiteral("config"), QStringLiteral("--type=bool"), QStringLiteral("--get"), QStringLiteral("push.autoSetupRemote")});
    return autoSetup.output.trimmed() != "true" && pushDefault != QLatin1String("current") && pushDefault != QLatin1String("matching");
}

QString GitRepository::defaultPushRemote() const
{
    const QString branch = currentBranch();
    for (const QString &key :
         {QStringLiteral("branch.%1.pushRemote").arg(branch), QStringLiteral("remote.pushDefault"), QStringLiteral("branch.%1.remote").arg(branch)}) {
        const QString remote = config(key);
        if (!remote.isEmpty()) {
            return remote;
        }
    }
    const QStringList remotes = QString::fromUtf8(run({QStringLiteral("remote")}).output).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (remotes.size() == 1) {
        return remotes.constFirst();
    }
    const QString origin = QStringLiteral("origin");
    return remotes.contains(origin) ? origin : QString();
}

QString GitRepository::commit(const QStringList &paths, const QString &message) const
{
    if (paths.isEmpty()) {
        return i18nc("@info", "Nothing was chosen to commit.");
    }
    const auto pathList = [](const QStringList &list) {
        QByteArray data;
        for (const QString &path : list) {
            data += path.toUtf8() + '\0';
        }
        return data;
    };

    // New files have to be known to git before a commit can name them.
    QStringList newFiles;
    const QList<GitStatus::Entry> entries = status().entries();
    for (const GitStatus::Entry &entry : entries) {
        if (entry.untracked && paths.contains(entry.path)) {
            newFiles.append(entry.path);
        }
    }
    if (!newFiles.isEmpty()) {
        const Result added =
            run({QStringLiteral("add"), QStringLiteral("--intent-to-add"), QStringLiteral("--pathspec-from-file=-"), QStringLiteral("--pathspec-file-nul")},
                pathList(newFiles));
        if (!added.ok) {
            return added.error;
        }
    }

    // The paths go through stdin, so names with special characters and long lists are no problem.
    // With paths, git commits just these (--only), whatever else is staged.
    const Result committed = run({QStringLiteral("commit"),
                                  QStringLiteral("--cleanup=strip"),
                                  QStringLiteral("--message=") + message,
                                  QStringLiteral("--pathspec-from-file=-"),
                                  QStringLiteral("--pathspec-file-nul")},
                                 pathList(paths));
    return committed.ok ? QString() : committed.error;
}
