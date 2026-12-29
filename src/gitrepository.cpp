/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitrepository.h"

#include <KLocalizedString>
#include <KShell>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <memory>

namespace
{
constexpr int Timeout = 60 * 1000;

/// For stdin, so names with special characters and long lists are no problem.
QByteArray pathList(const QStringList &paths)
{
    QByteArray data;
    for (const QString &path : paths) {
        data += GitRepository::literal(path).toUtf8() + '\0';
    }
    return data;
}

constexpr qint64 MaximumPointerSize = 1024; // from the specification of Git LFS

/// @return The size of the content that a pointer of Git LFS stands for, -1 if it is none.
qint64 sizeFromPointer(const QByteArray &text)
{
    if (!text.startsWith("version https://git-lfs.github.com/spec/") && !text.startsWith("version https://hawser.github.com/spec/")) {
        return -1;
    }
    const QList<QByteArray> lines = text.split('\n');
    for (const QByteArray &line : lines) {
        if (line.startsWith("size ")) {
            return line.mid(5).trimmed().toLongLong();
        }
    }
    return -1;
}

/// Of "%D" with full names, e.g. "HEAD -> refs/heads/main, tag: refs/tags/v1, refs/remotes/origin/main".
QList<GitRepository::Ref> parseRefs(const QString &text)
{
    using Ref = GitRepository::Ref;
    QList<Ref> refs;
    const QStringList names = text.split(QLatin1String(", "), Qt::SkipEmptyParts);
    for (QString name : names) {
        Ref::Kind kind = Ref::Local;
        if (name.startsWith(QLatin1String("HEAD -> "))) {
            kind = Ref::Current;
            name.remove(0, 8);
        } else if (name == QLatin1String("HEAD")) {
            kind = Ref::Current;
        } else if (name.startsWith(QLatin1String("tag: "))) {
            kind = Ref::Tag;
            name.remove(0, 5);
        }
        if (name.startsWith(QLatin1String("refs/remotes/"))) {
            if (name.endsWith(QLatin1String("/HEAD"))) {
                continue; // only points to a branch
            }
            kind = Ref::Remote;
            name.remove(0, 13);
        } else if (name.startsWith(QLatin1String("refs/heads/"))) {
            name.remove(0, 11);
        } else if (name.startsWith(QLatin1String("refs/tags/"))) {
            name.remove(0, 10);
        } else if (kind != Ref::Current) {
            continue; // the stash and the like
        }
        refs.append({name, kind});
    }
    return refs;
}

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
    // Messages that are parsed or shown as they are; no pager, no prompts. UTF-8, because git passes it
    // on to the password dialog (ksshaskpass), and Qt complains in its output about plain "C".
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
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

GitRepository::Result GitRepository::run(const QStringList &arguments, const QByteArray &input, int timeout, Questions questions) const
{
    const std::unique_ptr<QProcess> process = createGit(m_root);
    if (questions == Questions::Never) {
        // Stored passwords and keys are used, but nothing pops up for something the user has not started.
        QProcessEnvironment environment = process->processEnvironment();
        environment.insert(QStringLiteral("GIT_ASKPASS"), QStringLiteral("true"));
        environment.insert(QStringLiteral("SSH_ASKPASS"), QStringLiteral("true"));
        environment.insert(QStringLiteral("SSH_ASKPASS_REQUIRE"), QStringLiteral("force"));
        environment.insert(QStringLiteral("GCM_INTERACTIVE"), QStringLiteral("never"));
        process->setProcessEnvironment(environment);
        QProcess::UnixProcessParameters parameters;
        parameters.flags = QProcess::UnixProcessFlag::CreateNewSession; // no terminal either
        process->setUnixProcessParameters(parameters);
    }
    if (!m_indexFile.isEmpty()) {
        QProcessEnvironment environment = process->processEnvironment();
        environment.insert(QStringLiteral("GIT_INDEX_FILE"), m_indexFile);
        process->setProcessEnvironment(environment);
    }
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
    if (!process->waitForFinished(timeout)) {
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
        arguments << QStringLiteral("--") << literal(directory);
    }
    const Result result = run(arguments);
    return result.ok ? GitStatus::parse(result.output) : GitStatus();
}

GitStatus GitRepository::changes(NewFolders newFolders, Ignored ignored) const
{
    const Result result = run({QStringLiteral("status"),
                               QStringLiteral("--porcelain=v2"),
                               QStringLiteral("-z"),
                               QStringLiteral("--branch"),
                               QStringLiteral("--ahead-behind"),
                               newFolders == NewFolders::WithFiles ? QStringLiteral("--untracked-files=all") : QStringLiteral("--untracked-files=normal"),
                               ignored == Ignored::Included ? QStringLiteral("--ignored=traditional") : QStringLiteral("--ignored=no")});
    return result.ok ? GitStatus::parse(result.output) : GitStatus();
}

QList<GitRepository::Commit> GitRepository::log(int count) const
{
    LogQuery query;
    query.count = count;
    return log(query);
}

QList<GitRepository::Commit> GitRepository::log(const LogQuery &query) const
{
    QStringList arguments{QStringLiteral("log"),
                          QStringLiteral("-z"),
                          QStringLiteral("--no-show-signature"),
                          QStringLiteral("--no-color"),
                          QStringLiteral("--decorate=full"),
                          QStringLiteral("--format=%H%x1f%h%x1f%an%x1f%aI%x1f%D%x1f%P%x1f%s")};
    if (query.count >= 0) {
        arguments.append(QStringLiteral("--max-count=%1").arg(query.count));
    }
    if (query.skip > 0) {
        arguments.append(QStringLiteral("--skip=%1").arg(query.skip));
    }
    if (query.allBranches) {
        arguments += {QStringLiteral("--branches"), QStringLiteral("--remotes"), QStringLiteral("--tags"), QStringLiteral("HEAD")};
    }
    arguments.append(QStringLiteral("--"));
    for (const QString &path : query.paths) {
        arguments.append(literal(path));
    }
    const Result result = run(arguments, QByteArray(), -1);
    QList<Commit> commits;
    if (!result.ok) {
        return commits; // no commit yet
    }
    const QList<QByteArray> records = result.output.split('\0');
    for (const QByteArray &record : records) {
        const QStringList fields = QString::fromUtf8(record).split(QLatin1Char('\x1f'));
        if (fields.size() >= 7) {
            commits.append({fields.at(0),
                            fields.at(1),
                            fields.at(2),
                            QDateTime::fromString(fields.at(3), Qt::ISODate),
                            fields.mid(6).join(QLatin1Char(' ')),
                            parseRefs(fields.at(4)),
                            fields.at(5).split(QLatin1Char(' '), Qt::SkipEmptyParts)});
        }
    }
    return commits;
}

GitRepository::CommitDetails GitRepository::commitDetails(const QString &hash) const
{
    CommitDetails details;
    const Result info = run({QStringLiteral("show"),
                             QStringLiteral("-s"),
                             QStringLiteral("--no-show-signature"),
                             QStringLiteral("--format=%ae%x1f%cn%x1f%cI%x1f%B"),
                             hash,
                             QStringLiteral("--")});
    const QStringList fields = QString::fromUtf8(info.output).split(QLatin1Char('\x1f'));
    if (fields.size() >= 4) {
        details.authorEmail = fields.at(0);
        details.committer = fields.at(1);
        details.committed = QDateTime::fromString(fields.at(2), Qt::ISODate);
        details.message = fields.mid(3).join(QLatin1Char('\x1f')).trimmed();
    }
    // Compared with the first parent; --root for the first commit.
    const Result files = run({QStringLiteral("diff-tree"),
                              QStringLiteral("-r"),
                              QStringLiteral("-z"),
                              QStringLiteral("-M"),
                              QStringLiteral("--root"),
                              QStringLiteral("--no-commit-id"),
                              QStringLiteral("--name-status"),
                              QStringLiteral("--diff-merges=first-parent"), // diff-tree ignores --first-parent
                              hash});
    const QList<QByteArray> parts = files.output.split('\0');
    for (qsizetype i = 0; i + 1 < parts.size(); ++i) {
        const QByteArray &status = parts.at(i);
        if (status.isEmpty()) {
            continue;
        }
        GitStatus::Entry entry;
        switch (status.at(0)) {
        case 'A':
            entry.version = KVersionControlPlugin::AddedVersion;
            break;
        case 'D':
            entry.version = KVersionControlPlugin::RemovedVersion;
            break;
        default:
            entry.version = KVersionControlPlugin::LocallyModifiedVersion;
            break;
        }
        if ((status.at(0) == 'R' || status.at(0) == 'C') && i + 2 < parts.size()) {
            entry.originalPath = QString::fromUtf8(parts.at(++i));
        }
        entry.path = QString::fromUtf8(parts.at(++i));
        details.files.append(entry);
    }
    return details;
}

QString GitRepository::saveFileAt(const QString &hash, const QString &path, const QString &target) const
{
    // --filters: as a checkout would write it, e.g. the content of a file in Git LFS.
    const Result result = run({QStringLiteral("cat-file"), QStringLiteral("--filters"), hash + QLatin1Char(':') + path}, QByteArray(), -1);
    if (!result.ok) {
        return result.error;
    }
    QFile file(target);
    if (!file.open(QIODevice::WriteOnly) || file.write(result.output) != result.output.size()) {
        return i18nc("@info %1 is a file, %2 an error", "%1 could not be written: %2", target, file.errorString());
    }
    return QString();
}

QList<GitRepository::Branch> GitRepository::branches() const
{
    const Result result = run({QStringLiteral("for-each-ref"),
                               QStringLiteral("--sort=-committerdate"),
                               QStringLiteral("--format=%(HEAD)%1f%(symref)%1f%(refname)"),
                               QStringLiteral("refs/heads"),
                               QStringLiteral("refs/remotes")});
    const QStringList remotes = QString::fromUtf8(run({QStringLiteral("remote")}).output).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QList<Branch> local;
    QList<Branch> remote;
    QStringList localNames;
    const QStringList lines = QString::fromUtf8(result.output).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const QStringList fields = line.split(QLatin1Char('\x1f'));
        if (fields.size() != 3) {
            continue;
        }
        Branch branch;
        const QString &ref = fields.at(2);
        if (ref.startsWith(QLatin1String("refs/heads/"))) {
            branch.name = ref.mid(11);
            branch.localName = branch.name;
            branch.current = fields.at(0) == QLatin1String("*");
            localNames.append(branch.name);
            local.append(branch);
        } else if (fields.at(1).isEmpty()) { // not origin/HEAD, which only points to a branch
            branch.name = ref.mid(13);
            branch.remote = true;
            for (const QString &name : remotes) {
                if (branch.name.startsWith(name + QLatin1Char('/'))) {
                    branch.localName = branch.name.mid(name.size() + 1);
                }
            }
            if (!branch.localName.isEmpty()) {
                remote.append(branch);
            }
        }
    }
    for (const Branch &branch : std::as_const(remote)) {
        if (!localNames.contains(branch.localName)) {
            local.append(branch);
        }
    }
    return local;
}

bool GitRepository::isValidTagName(const QString &name) const
{
    if (name.isEmpty() || name.startsWith(QLatin1Char('-'))) {
        return false;
    }
    const QString ref = QStringLiteral("refs/tags/") + name;
    return run({QStringLiteral("check-ref-format"), ref}).ok
        && !run({QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("--quiet"), ref}).ok;
}

QStringList GitRepository::tags() const
{
    const Result result =
        run({QStringLiteral("for-each-ref"), QStringLiteral("--sort=-creatordate"), QStringLiteral("--format=%(refname:short)"), QStringLiteral("refs/tags")});
    return QString::fromUtf8(result.output).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

QString GitRepository::createBranch(const QString &name, const QString &base) const
{
    QStringList arguments{QStringLiteral("branch"), QStringLiteral("--"), name};
    if (!base.isEmpty()) {
        arguments.append(base);
    }
    const Result result = run(arguments);
    return result.ok ? QString() : result.error;
}

QString GitRepository::createTag(const QString &name, const QString &message, const QString &commit) const
{
    QStringList arguments{QStringLiteral("tag")};
    if (!message.trimmed().isEmpty()) {
        arguments += {QStringLiteral("--annotate"), QStringLiteral("--message"), message.trimmed()};
    }
    arguments += {QStringLiteral("--"), name};
    if (!commit.isEmpty()) {
        arguments.append(commit);
    }
    const Result result = run(arguments);
    return result.ok ? QString() : result.error;
}

bool GitRepository::isValidBranchName(const QString &name) const
{
    // "@{-1}" and the like are valid for git, but mean another branch.
    const Result result = run({QStringLiteral("check-ref-format"), QStringLiteral("--branch"), name});
    return result.ok && QString::fromUtf8(result.output).trimmed() == name;
}

QString GitRepository::deleteBranch(const QString &name, Deletion deletion) const
{
    const Result result =
        run({QStringLiteral("branch"), deletion == Deletion::Always ? QStringLiteral("-D") : QStringLiteral("-d"), QStringLiteral("--"), name});
    return result.ok ? QString() : result.error;
}

QString GitRepository::gitDirectory() const
{
    const Result result = run({QStringLiteral("rev-parse"), QStringLiteral("--absolute-git-dir")});
    return result.ok ? QString::fromUtf8(result.output).chopped(1) : QString();
}

QString GitRepository::commonDirectory() const
{
    const Result result = run({QStringLiteral("rev-parse"), QStringLiteral("--git-common-dir")});
    return result.ok ? QDir::cleanPath(QDir(m_root).absoluteFilePath(QString::fromUtf8(result.output).chopped(1))) : QString();
}

GitRepository::Pending GitRepository::pending() const
{
    const QDir dir(gitDirectory());
    // A rebase that stops has a CHERRY_PICK_HEAD as well.
    if (dir.exists(QStringLiteral("rebase-merge")) || dir.exists(QStringLiteral("rebase-apply"))) {
        return Pending::Rebase;
    }
    if (dir.exists(QStringLiteral("MERGE_HEAD"))) {
        return Pending::Merge;
    }
    if (dir.exists(QStringLiteral("CHERRY_PICK_HEAD"))) {
        return Pending::CherryPick;
    }
    if (dir.exists(QStringLiteral("REVERT_HEAD"))) {
        return Pending::Revert;
    }
    return Pending::None;
}

QString GitRepository::abortPending() const
{
    QString command;
    switch (pending()) {
    case Pending::Merge:
        command = QStringLiteral("merge");
        break;
    case Pending::CherryPick:
        command = QStringLiteral("cherry-pick");
        break;
    case Pending::Revert:
        command = QStringLiteral("revert");
        break;
    case Pending::Rebase:
        command = QStringLiteral("rebase");
        break;
    case Pending::None:
        return QString();
    }
    const Result result = run({command, QStringLiteral("--abort")}, QByteArray(), -1);
    return result.ok ? QString() : result.error;
}

QString GitRepository::mergingBranch() const
{
    // "Merge branch 'feature/x'", "Merge remote-tracking branch 'origin/main'", "Merge branch 'a' into b"
    QFile file(gitDirectory() + QStringLiteral("/MERGE_MSG"));
    if (!file.open(QIODevice::ReadOnly)) {
        return QString();
    }
    static const QRegularExpression first(QStringLiteral("^Merge (?:remote-tracking )?branch '([^']+)'( of )?"));
    const QRegularExpressionMatch match = first.match(QString::fromUtf8(file.readLine()));
    const QString branch = match.captured(1);
    if (match.capturedLength(2) > 0) {
        // A pull: "Merge branch 'main' of <address>", which is origin/main here and not the local main.
        const Result result = run({QStringLiteral("for-each-ref"),
                                   QStringLiteral("--points-at=MERGE_HEAD"),
                                   QStringLiteral("--format=%(refname:lstrip=2)"),
                                   QStringLiteral("refs/remotes")});
        const QStringList remotes = QString::fromUtf8(result.output).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &remote : remotes) {
            if (remote.endsWith(QLatin1Char('/') + branch)) {
                return remote;
            }
        }
    }
    return branch;
}

int GitRepository::commitsToMerge(const QString &branch) const
{
    const Result result = run({QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("HEAD..") + branch, QStringLiteral("--")});
    return result.ok ? QString::fromUtf8(result.output).trimmed().toInt() : 0;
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

QString GitRepository::literal(const QString &path)
{
    return QStringLiteral(":(literal)") + path;
}

bool GitRepository::hasCommits() const
{
    return run({QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("--quiet"), QStringLiteral("HEAD")}).ok;
}

QHash<QString, GitRepository::LineCount> GitRepository::lineCounts() const
{
    const QStringList arguments{QStringLiteral("diff"),
                                QStringLiteral("--numstat"),
                                QStringLiteral("-z"),
                                QStringLiteral("--no-ext-diff"),
                                QStringLiteral("--find-renames"),
                                hasCommits() ? QStringLiteral("HEAD") : QStringLiteral("--cached"),
                                QStringLiteral("--")};
    // Not only for the numbers: git would hash each of these large files.
    Result result = run(arguments + QStringList{QStringLiteral("."), QStringLiteral(":(exclude,attr:filter=lfs)")});
    if (!result.ok) {
        result = run(arguments); // an old git
    }
    QHash<QString, LineCount> counts;
    const QList<QByteArray> records = result.output.split('\0');
    for (qsizetype i = 0; i < records.size(); ++i) {
        // "3<tab>1<tab>path", "-" for binary files; of a renamed file the path is empty and the old
        // and the new one follow as records of their own.
        const QList<QByteArray> fields = records.at(i).split('\t');
        if (fields.size() < 3) {
            continue;
        }
        QByteArray path = fields.mid(2).join('\t');
        if (path.isEmpty()) {
            i += 2;
            path = records.value(i);
        }
        bool isText = false;
        LineCount count;
        const int added = fields.at(0).toInt(&isText);
        if (isText) {
            count = {added, fields.at(1).toInt()};
        }
        counts.insert(QString::fromUtf8(path), count);
    }
    return counts;
}

GitRepository::LfsFiles GitRepository::lfsFiles(const QStringList &paths) const
{
    LfsFiles files;
    if (paths.isEmpty()) {
        return files;
    }
    QByteArray input;
    for (const QString &path : paths) {
        input += path.toUtf8() + '\0'; // plain paths, not pathspecs
    }
    const Result result = run({QStringLiteral("check-attr"), QStringLiteral("-z"), QStringLiteral("--stdin"), QStringLiteral("filter")}, input);
    const QList<QByteArray> fields = result.output.split('\0'); // path, "filter", value
    for (qsizetype i = 0; i + 2 < fields.size(); i += 3) {
        if (fields.at(i + 2) == "lfs") {
            files.paths.append(QString::fromUtf8(fields.at(i)));
        }
    }
    if (!files.paths.isEmpty()) {
        files.state = lfsState();
        files.hook = lfsHook();
    }
    return files;
}

GitRepository::LfsState GitRepository::lfsState() const
{
    // Git prefers "process". Usually both are "git-lfs …", but it may be a path.
    QString command = config(QStringLiteral("filter.lfs.process"));
    if (command.isEmpty()) {
        command = config(QStringLiteral("filter.lfs.clean"));
    }
    QString program = KShell::splitArgs(command).value(0);
    if (program.isEmpty() || program == QLatin1String("git")) { // "git lfs …" or "git-lfs …"
        program = QStringLiteral("git-lfs");
    }
    bool installed = !QStandardPaths::findExecutable(program).isEmpty();
    if (!installed) {
        // Git looks in its own folder as well.
        const QString gitFolder = QString::fromUtf8(run({QStringLiteral("--exec-path")}).output).trimmed();
        installed = !QStandardPaths::findExecutable(program, {gitFolder}).isEmpty();
    }
    if (!installed) {
        return LfsState::NotInstalled;
    }
    return command.isEmpty() ? LfsState::NotSetUp : LfsState::Working;
}

QString GitRepository::prePushHook() const
{
    // Also with core.hooksPath, and in an additional worktree.
    const Result result = run({QStringLiteral("rev-parse"), QStringLiteral("--git-path"), QStringLiteral("hooks/pre-push")});
    return result.ok ? QDir::cleanPath(QDir(m_root).absoluteFilePath(QString::fromUtf8(result.output).chopped(1))) : QString();
}

GitRepository::LfsHook GitRepository::lfsHook() const
{
    QFile hook(prePushHook());
    if (!hook.exists()) {
        return LfsHook::Missing;
    }
    if (!QFileInfo(hook).isExecutable() || !hook.open(QIODevice::ReadOnly)) {
        return LfsHook::Foreign; // git ignores it, and Git LFS does not repair it
    }
    constexpr qint64 MaximumSize = 1000 * 1000;
    const QList<QByteArray> lines = hook.read(MaximumSize).split('\n');
    for (const QByteArray &line : lines) {
        if (!line.trimmed().startsWith('#') && (line.contains("git lfs pre-push") || line.contains("git-lfs pre-push"))) {
            return LfsHook::Working;
        }
    }
    return LfsHook::Foreign;
}

bool GitRepository::usesLfs() const
{
    return !trackedLfsFiles().isEmpty();
}

QStringList GitRepository::trackedLfsFiles() const
{
    const Result result = run({QStringLiteral("ls-files"), QStringLiteral("-z"), QStringLiteral("--"), QStringLiteral(":(attr:filter=lfs)")});
    return QString::fromUtf8(result.output).split(QChar(0), Qt::SkipEmptyParts);
}

int GitRepository::missingLfsFiles() const
{
    const QDir root(m_root);
    const QStringList paths = trackedLfsFiles();
    int count = 0;
    for (const QString &path : paths) {
        QFile file(root.filePath(path));
        const qint64 size = file.size();
        if (size > 0 && size < MaximumPointerSize && file.open(QIODevice::ReadOnly) && sizeFromPointer(file.readAll()) >= 0) {
            ++count;
        }
    }
    if (count > 0 && (!config(QStringLiteral("lfs.fetchinclude")).isEmpty() || !config(QStringLiteral("lfs.fetchexclude")).isEmpty())) {
        return 0;
    }
    return count;
}

GitRepository::LfsLockList GitRepository::lfsLocks() const
{
    // With --json git-lfs succeeds without any lock if it does not reach the server. So ask without it, and
    // then for the details of this answer, which git-lfs has saved.
    constexpr int ServerTimeout = 30 * 1000;
    const Result asked = run({QStringLiteral("lfs"), QStringLiteral("locks"), QStringLiteral("--verify")}, QByteArray(), ServerTimeout, Questions::Never);
    LfsLockList list = cachedLfsLocks();
    if (!asked.ok) {
        list.error = asked.error;
    }
    return list;
}

GitRepository::LfsLockList GitRepository::cachedLfsLocks() const
{
    const Result result =
        run({QStringLiteral("lfs"), QStringLiteral("locks"), QStringLiteral("--verify"), QStringLiteral("--cached"), QStringLiteral("--json")});
    LfsLockList list;
    const QJsonObject answer = QJsonDocument::fromJson(result.output).object();
    for (const bool ours : {true, false}) {
        const QJsonArray locks = answer.value(ours ? QLatin1String("ours") : QLatin1String("theirs")).toArray();
        for (const QJsonValue &value : locks) {
            const QJsonObject lock = value.toObject();
            list.locks.append({lock.value(QLatin1String("id")).toString(),
                               lock.value(QLatin1String("path")).toString(),
                               lock.value(QLatin1String("owner")).toObject().value(QLatin1String("name")).toString(),
                               QDateTime::fromString(lock.value(QLatin1String("locked_at")).toString(), Qt::ISODate),
                               ours});
        }
    }
    std::sort(list.locks.begin(), list.locks.end(), [](const LfsLock &a, const LfsLock &b) {
        return a.path < b.path;
    });
    return list;
}

QString GitRepository::lockLfsFiles(const QStringList &paths) const
{
    const Result result = run(QStringList{QStringLiteral("lfs"), QStringLiteral("lock"), QStringLiteral("--")} + paths, QByteArray(), -1);
    return result.ok ? QString() : result.error;
}

QString GitRepository::unlockLfsFiles(const QList<LfsLock> &locks, bool force) const
{
    QStringList errors;
    for (const LfsLock &lock : locks) {
        QStringList arguments{QStringLiteral("lfs"), QStringLiteral("unlock")};
        if (force) {
            arguments << QStringLiteral("--force");
        }
        // By its path git-lfs also checks for changes and makes the file read-only again; but it may be
        // on another branch.
        if (lock.ours && QFileInfo::exists(QDir(m_root).filePath(lock.path))) {
            arguments << QStringLiteral("--") << lock.path;
        } else {
            arguments << QStringLiteral("--id=") + lock.id;
        }
        const Result result = run(arguments, QByteArray(), -1);
        if (!result.ok) {
            errors << lock.path + QLatin1String(": ") + result.error;
        }
    }
    return errors.join(QLatin1Char('\n'));
}

bool GitRepository::hasLockableFiles() const
{
    return !run({QStringLiteral("ls-files"), QStringLiteral("-z"), QStringLiteral("--"), QStringLiteral(":(attr:lockable)")}).output.isEmpty();
}

QString GitRepository::foreignHookText() const
{
    return i18nc("@info %1 is a file, %2 a command",
                 "The hook “%1” does not run Git LFS. A push uploads only the pointers then, and the content of the files is missing for everybody else. "
                 "Add this line to the hook: %2",
                 prePushHook(),
                 QStringLiteral("git lfs pre-push \"$@\""));
}

QString GitRepository::setUpLfs() const
{
    const Result result = run({QStringLiteral("lfs"), QStringLiteral("install"), QStringLiteral("--local")});
    if (result.ok) {
        return QString();
    }
    if (lfsState() == LfsState::Working) {
        // Git LFS never replaces a hook of somebody else, and neither do we. The other hooks only matter for locks.
        switch (lfsHook()) {
        case LfsHook::Working:
            return QString();
        case LfsHook::Foreign:
            return foreignHookText();
        case LfsHook::Missing:
            return QString::fromUtf8(result.output).trimmed() + result.error;
        }
    }
    return result.error;
}

QString GitRepository::lfsProblem(const QString &path, LfsState state) const
{
    if (state == LfsState::Working) {
        return QString();
    }
    const QString size = QLocale().formattedDataSize(QFileInfo(QDir(m_root).filePath(path)).size());
    if (state == LfsState::NotSetUp) {
        return i18nc("@info %1 is a file, %2 its size",
                     "“%1” (%2) should go to Git LFS, but Git LFS is not set up in this repository. "
                     "Without it the file would become a permanent part of the history, and many servers would refuse the push.",
                     path,
                     size);
    }
    return i18nc("@info %1 is a file, %2 its size",
                 "“%1” (%2) should go to Git LFS, but Git LFS is not installed on this computer. Install the package “git-lfs”.",
                 path,
                 size);
}

QStringList GitRepository::existingFiles(const QStringList &paths) const
{
    QStringList files;
    QStringList folders;
    for (const QString &path : paths) {
        const QFileInfo info(QDir(m_root).filePath(path));
        if (info.isDir() && !info.isSymLink()) {
            folders.append(literal(path));
        } else if (info.exists()) {
            files.append(path);
        }
    }
    if (!folders.isEmpty()) {
        const Result result = run(QStringList{QStringLiteral("ls-files"),
                                              QStringLiteral("-z"),
                                              QStringLiteral("--cached"),
                                              QStringLiteral("--others"),
                                              QStringLiteral("--exclude-standard"),
                                              QStringLiteral("--")}
                                  + folders);
        const QList<QByteArray> names = result.output.split('\0');
        for (const QByteArray &name : names) {
            if (!name.isEmpty()) {
                files.append(QString::fromUtf8(name));
            }
        }
    }
    return files;
}

QString GitRepository::repairStagedLfsFiles(const QStringList &paths, bool wholeIndex) const
{
    // ":<mode> <mode> <hash> <hash> <status>", then the path.
    const Result staged = run({QStringLiteral("diff"),
                               QStringLiteral("--cached"),
                               QStringLiteral("--raw"),
                               QStringLiteral("-z"),
                               QStringLiteral("--no-abbrev"),
                               QStringLiteral("--no-renames"),
                               QStringLiteral("--no-ext-diff"),
                               QStringLiteral("--diff-filter=d")});
    const QList<QByteArray> fields = staged.output.split('\0');
    const QSet<QString> chosen(paths.cbegin(), paths.cend());
    QHash<QString, QByteArray> hashes;
    for (qsizetype i = 0; i + 1 < fields.size(); i += 2) {
        const QString path = QString::fromUtf8(fields.at(i + 1));
        if (wholeIndex || chosen.contains(path)) {
            hashes.insert(path, fields.at(i).split(' ').value(3));
        }
    }
    const LfsFiles lfs = lfsFiles(hashes.keys());
    if (lfs.paths.isEmpty()) {
        return QString();
    }
    if (lfs.state != LfsState::Working) {
        return lfsProblem(lfs.paths.constFirst(), lfs.state);
    }
    QByteArray input;
    for (const QString &path : lfs.paths) {
        input += hashes.value(path) + '\n';
    }
    const QList<QByteArray> sizes = run({QStringLiteral("cat-file"), QStringLiteral("--batch-check=%(objectsize)")}, input).output.split('\n');
    QStringList inFullSize;
    for (qsizetype i = 0; i < lfs.paths.size(); ++i) {
        if (sizes.value(i).toLongLong() >= MaximumPointerSize) {
            inFullSize.append(lfs.paths.at(i));
        }
    }
    if (inFullSize.isEmpty()) {
        return QString();
    }
    if (wholeIndex) {
        // Staged, then changed again: staging it now would commit other content than the user has chosen.
        const Result changed = run({QStringLiteral("diff"), QStringLiteral("--name-only"), QStringLiteral("-z"), QStringLiteral("--no-ext-diff")});
        const QList<QByteArray> names = changed.output.split('\0');
        for (const QString &path : std::as_const(inFullSize)) {
            if (names.contains(path.toUtf8())) {
                return i18nc("@info", "The staged part of “%1” is not stored in Git LFS. Check the whole file.", path);
            }
        }
    }
    const Result repaired =
        run({QStringLiteral("add"), QStringLiteral("--renormalize"), QStringLiteral("--pathspec-from-file=-"), QStringLiteral("--pathspec-file-nul")},
            pathList(inFullSize),
            -1);
    return repaired.ok ? QString() : repaired.error;
}

QString GitRepository::typePattern(const QString &path)
{
    const QFileInfo info(path);
    if (path.endsWith(QLatin1Char('/')) || info.completeBaseName().isEmpty() || info.suffix().isEmpty()) {
        return QString(); // also for a file like ".log", which is only a suffix
    }
    return QLatin1String("*.") + ignorePattern(info.suffix()).mid(1);
}

QString GitRepository::storeInLfs(const QString &path) const
{
    QString error;
    if (lfsState() != LfsState::Working) {
        error = setUpLfs();
        if (lfsState() != LfsState::Working) {
            return error;
        }
    }
    QStringList arguments{QStringLiteral("lfs"), QStringLiteral("track")};
    // Not typePattern(): "git lfs track" would escape the backslashes in it.
    QString pattern = QStringLiteral("*.");
    const QString suffix = QFileInfo(path).suffix();
    for (const QChar c : suffix) {
        const bool special = c == QLatin1Char('*') || c == QLatin1Char('?') || c == QLatin1Char('[');
        pattern += special ? QLatin1Char('[') + QString(c) + QLatin1Char(']') : QString(c);
    }
    if (typePattern(path).isEmpty() || suffix.contains(QLatin1Char('\\'))) {
        arguments << QStringLiteral("--filename") << path;
    } else {
        arguments << pattern;
    }
    const Result result = run(arguments);
    if (!result.ok) {
        return result.error.isEmpty() ? QString::fromUtf8(result.output) : result.error;
    }
    const QString attributes = QStringLiteral(".gitattributes");
    if (!run({QStringLiteral("ls-files"), QStringLiteral("--error-unmatch"), QStringLiteral("--"), literal(attributes)}).ok) {
        const QString addError = add({attributes});
        if (!addError.isEmpty()) {
            return addError;
        }
    }
    return error;
}

int GitRepository::versionedFilesOfType(const QString &path) const
{
    const QString pattern = typePattern(path);
    if (pattern.isEmpty()) {
        return 0;
    }
    const Result result = run({QStringLiteral("ls-files"), QStringLiteral("-z"), QStringLiteral("--"), pattern});
    return int(result.output.count('\0'));
}

bool GitRepository::lfsBlocksAdding(const QStringList &paths) const
{
    return lfsFiles(existingFiles(paths)).state == LfsState::NotSetUp;
}

QString GitRepository::add(const QStringList &paths) const
{
    const LfsFiles lfs = lfsFiles(existingFiles(paths));
    if (lfs.state != LfsState::Working) {
        return lfsProblem(lfs.paths.constFirst(), lfs.state);
    }
    // Git LFS copies and hashes large files: no time limit for them.
    const Result result = run({QStringLiteral("add"), QStringLiteral("--pathspec-from-file=-"), QStringLiteral("--pathspec-file-nul")},
                              pathList(paths),
                              lfs.paths.isEmpty() ? Timeout : -1);
    return result.ok ? QString() : result.error;
}

GitRepository::RevertPlan GitRepository::revertPlan(const QList<GitStatus::Entry> &entries, bool deleteAdded) const
{
    RevertPlan plan;
    const auto onDisk = [this](const QString &path) {
        const QFileInfo info(m_root + QLatin1Char('/') + path);
        return info.exists() || info.isSymLink();
    };
    for (const GitStatus::Entry &entry : entries) {
        switch (entry.version) {
        case KVersionControlPlugin::UnversionedVersion:
        case KVersionControlPlugin::IgnoredVersion:
        case KVersionControlPlugin::ConflictingVersion:
        case KVersionControlPlugin::NormalVersion:
            continue;
        case KVersionControlPlugin::AddedVersion:
            plan.unadded.append(entry.path);
            if (deleteAdded && onDisk(entry.path)) {
                plan.toTrash.append(entry.path);
            }
            continue;
        default:
            break;
        }
        // Modified, deleted, renamed: git writes the old state, also over a new file of the same name.
        for (const QString &path : {entry.path, entry.originalPath}) {
            if (path.isEmpty()) {
                continue;
            }
            plan.restored.append(path);
            if (onDisk(path)) {
                plan.toTrash.append(path);
            }
        }
    }
    return plan;
}

QString GitRepository::revert(const RevertPlan &plan) const
{
    // Git LFS may download the old content: no time limit.
    if (!plan.restored.isEmpty()) {
        const Result result = run({QStringLiteral("restore"),
                                   QStringLiteral("--source=HEAD"),
                                   QStringLiteral("--staged"),
                                   QStringLiteral("--worktree"),
                                   QStringLiteral("--pathspec-from-file=-"),
                                   QStringLiteral("--pathspec-file-nul")},
                                  pathList(plan.restored),
                                  -1);
        if (!result.ok) {
            return result.error;
        }
    }
    if (!plan.unadded.isEmpty()) {
        // Not "restore --staged": it needs a commit. "-f" for added files that were changed afterwards;
        // with --cached it never touches the disk.
        const Result result = run({QStringLiteral("rm"),
                                   QStringLiteral("--cached"),
                                   QStringLiteral("-f"),
                                   QStringLiteral("-q"),
                                   QStringLiteral("--ignore-unmatch"),
                                   QStringLiteral("--pathspec-from-file=-"),
                                   QStringLiteral("--pathspec-file-nul")},
                                  pathList(plan.unadded));
        if (!result.ok) {
            return result.error;
        }
    }
    return QString();
}

QString GitRepository::stopVersioning(const QStringList &paths) const
{
    const Result result = run({QStringLiteral("rm"),
                               QStringLiteral("-r"),
                               QStringLiteral("--cached"),
                               QStringLiteral("-f"),
                               QStringLiteral("-q"),
                               QStringLiteral("--pathspec-from-file=-"),
                               QStringLiteral("--pathspec-file-nul")},
                              pathList(paths));
    return result.ok ? QString() : result.error;
}

QList<GitRepository::Stash> GitRepository::stashes() const
{
    const Result result = run({QStringLiteral("stash"), QStringLiteral("list"), QStringLiteral("-z"), QStringLiteral("--format=%H%x1f%cI%x1f%gs")});
    QList<Stash> list;
    // "On main: the name" when the user gave one, "WIP on main: abc1234 last commit" otherwise.
    static const QRegularExpression subject(QStringLiteral("^(WIP on|On) (.*?): (.*)$"), QRegularExpression::DotMatchesEverythingOption);
    const QList<QByteArray> records = result.output.split('\0');
    for (const QByteArray &record : records) {
        const QStringList fields = QString::fromUtf8(record).split(QLatin1Char('\x1f'));
        if (fields.size() < 3) {
            continue;
        }
        Stash stash{fields.at(0), QString(), QString(), QDateTime::fromString(fields.at(1), Qt::ISODate)};
        const QRegularExpressionMatch match = subject.match(fields.mid(2).join(QLatin1Char('\x1f')));
        if (match.hasMatch()) {
            const QString branch = match.captured(2);
            stash.branch = branch == QLatin1String("(no branch)") ? QString() : branch;
            stash.message = match.captured(1) == QLatin1String("On") ? match.captured(3) : QString();
        }
        list.append(stash);
    }
    return list;
}

QString GitRepository::stashRef(const QString &commit) const
{
    const QList<Stash> list = stashes();
    for (int i = 0; i < list.size(); ++i) {
        if (list.at(i).commit == commit) {
            return QStringLiteral("stash@{%1}").arg(i);
        }
    }
    return QString();
}

QList<GitStatus::Entry> GitRepository::stashFiles(const QString &commit) const
{
    QList<GitStatus::Entry> files = commitDetails(commit).files;
    GitStatus::Entry untracked;
    untracked.untracked = true;
    const QList<GitStatus::Entry> untrackedFiles = commitDetails(stashCommitOf(commit, untracked)).files; // none without this commit
    for (GitStatus::Entry entry : untrackedFiles) {
        entry.untracked = true;
        files.append(entry);
    }
    return files;
}

QString GitRepository::stashCommitOf(const QString &commit, const GitStatus::Entry &entry)
{
    return entry.untracked ? commit + QLatin1String("^3") : commit;
}

QString GitRepository::dropStash(const QString &commit) const
{
    const QString ref = stashRef(commit);
    if (ref.isEmpty()) {
        return QString(); // gone already
    }
    const Result result = run({QStringLiteral("stash"), QStringLiteral("drop"), QStringLiteral("--quiet"), ref});
    return result.ok ? QString() : result.error;
}

QString GitRepository::stash(const QList<GitStatus::Entry> &entries, const QString &name) const
{
    QStringList added; // not in the last commit
    QStringList committed; // changed or deleted, also the old names of renamed files
    QStringList untracked;
    for (const GitStatus::Entry &entry : entries) {
        const QFileInfo info(m_root + QLatin1Char('/') + entry.path);
        const bool onDisk = info.exists() || info.isSymLink();
        if (entry.untracked) {
            if (onDisk) {
                untracked.append(entry.path);
            }
        } else if (entry.version == KVersionControlPlugin::AddedVersion || !entry.originalPath.isEmpty()) {
            if (onDisk) {
                added.append(entry.path);
            }
            if (!entry.originalPath.isEmpty()) {
                committed.append(entry.originalPath);
            }
        } else if (entry.version != KVersionControlPlugin::ConflictingVersion) {
            committed.append(entry.path);
        }
    }
    const QStringList paths = committed + added + untracked;
    if (paths.isEmpty()) {
        return i18nc("@info", "These files have no changes to stash.");
    }

    // With paths, "git stash push" also stashes everything that is staged in other files. So it gets an index
    // of its own, as of the last commit, with only the chosen added files. A copy, because it knows which files
    // are unchanged: otherwise git would read all of them.
    const QTemporaryDir folder;
    if (!folder.isValid()) {
        return folder.errorString();
    }
    GitRepository other(m_root);
    other.m_indexFile = folder.filePath(QStringLiteral("index"));
    QFile::copy(gitDirectory() + QLatin1String("/index"), other.m_indexFile);
    const QStringList fromInput{QStringLiteral("--pathspec-from-file=-"), QStringLiteral("--pathspec-file-nul")};
    // Large files take their time: no time limit.
    Result result = other.run({QStringLiteral("read-tree"), QStringLiteral("--reset"), QStringLiteral("HEAD")}, QByteArray(), -1);
    if (result.ok && !added.isEmpty()) {
        // "-f": a file can be added although it is ignored.
        result = other.run(QStringList{QStringLiteral("add"), QStringLiteral("-f")} + fromInput, pathList(added), -1);
    }
    if (!result.ok) {
        return result.error;
    }
    QStringList arguments{QStringLiteral("stash"), QStringLiteral("push")};
    if (!untracked.isEmpty()) {
        arguments.append(QStringLiteral("--include-untracked"));
    }
    if (!name.isEmpty()) {
        arguments += {QStringLiteral("--message"), name};
    }
    result = other.run(arguments + fromInput, pathList(paths), -1);
    if (!result.ok) {
        return result.error;
    }
    // Git's messages are not translated (LC_ALL=C.UTF-8).
    if (result.output.contains("No local changes to save")) {
        return i18nc("@info", "These files have no changes to stash.");
    }

    // The files are as in the last commit now; the real index follows. This never touches the disk.
    if (!committed.isEmpty()) {
        result = run(QStringList{QStringLiteral("restore"), QStringLiteral("--source=HEAD"), QStringLiteral("--staged")} + fromInput, pathList(committed));
    }
    if (result.ok && !added.isEmpty()) {
        result =
            run(QStringList{QStringLiteral("rm"), QStringLiteral("--cached"), QStringLiteral("-f"), QStringLiteral("-q"), QStringLiteral("--ignore-unmatch")}
                    + fromInput,
                pathList(added));
    }
    return result.ok
        ? QString()
        : i18nc("@info %1 is an error message", "The changes are in the stash, but some files are still staged for the next commit.\n\n%1", result.error);
}

bool GitRepository::hasConflictMarkers(const QString &file)
{
    QFile content(file);
    if (!content.open(QIODevice::ReadOnly)) {
        return false; // deleted: resolved by removing it
    }
    while (!content.atEnd()) {
        const QByteArray line = content.readLine(4096);
        if (line.startsWith("<<<<<<< ") || line.startsWith(">>>>>>> ")) {
            return true;
        }
    }
    return false;
}

QString GitRepository::resolveWith(const QStringList &paths, Side side) const
{
    const QString which = side == Side::Mine ? QStringLiteral("--ours") : QStringLiteral("--theirs");
    for (const QString &path : paths) {
        const Result result = run({QStringLiteral("checkout"), which, QStringLiteral("--"), literal(path)});
        if (!result.ok) {
            // That side deleted the file: taking it means deleting it.
            if (!result.error.contains(QLatin1String("does not have"))) {
                return result.error;
            }
            const Result removed = run({QStringLiteral("rm"), QStringLiteral("-q"), QStringLiteral("-f"), QStringLiteral("--"), literal(path)});
            if (!removed.ok) {
                return removed.error;
            }
            continue;
        }
        const Result added = run({QStringLiteral("add"), QStringLiteral("--"), literal(path)});
        if (!added.ok) {
            return added.error;
        }
    }
    return QString();
}

QString GitRepository::markResolved(const QStringList &paths) const
{
    QStringList unresolved;
    for (const QString &path : paths) {
        if (hasConflictMarkers(m_root + QLatin1Char('/') + path)) {
            unresolved.append(path);
        }
    }
    if (!unresolved.isEmpty()) {
        return i18ncp("@info %2 is a list of files",
                      "This file still has conflict markers (<<<<<<< and >>>>>>>): %2. Resolve the conflicts first.",
                      "These files still have conflict markers (<<<<<<< and >>>>>>>): %2. Resolve the conflicts first.",
                      int(unresolved.size()),
                      unresolved.join(QLatin1String(", ")));
    }
    // -A: also a file that was resolved by deleting it.
    const Result result =
        run({QStringLiteral("add"), QStringLiteral("-A"), QStringLiteral("--pathspec-from-file=-"), QStringLiteral("--pathspec-file-nul")}, pathList(paths));
    return result.ok ? QString() : result.error;
}

QString GitRepository::ignorePattern(const QString &path)
{
    QString pattern = QStringLiteral("/"); // only in the root, not in every folder
    for (const QChar c : path) {
        if (c == QLatin1Char('\\') || c == QLatin1Char('*') || c == QLatin1Char('?') || c == QLatin1Char('[')) {
            pattern += QLatin1Char('\\');
        }
        pattern += c;
    }
    if (pattern.endsWith(QLatin1Char(' '))) { // git would drop it
        pattern.insert(pattern.size() - 1, QLatin1Char('\\'));
    }
    return pattern;
}

QString GitRepository::newFolderOf(const QString &path) const
{
    const QString topFolder = path.section(QLatin1Char('/'), 0, 0);
    if (topFolder == path) {
        return QString(); // directly in the root
    }
    const Result result = run({QStringLiteral("status"),
                               QStringLiteral("--porcelain"),
                               QStringLiteral("-z"),
                               QStringLiteral("--untracked-files=normal"),
                               QStringLiteral("--"),
                               literal(topFolder)});
    const QList<QByteArray> lines = result.output.split('\0');
    for (const QByteArray &line : lines) {
        const QString folder = QString::fromUtf8(line.mid(3));
        if (line.startsWith("?? ") && folder.endsWith(QLatin1Char('/')) && path.startsWith(folder)) {
            return folder;
        }
    }
    return QString();
}

QString GitRepository::ignore(const QStringList &patterns) const
{
    QFile file(QDir(m_root).filePath(QStringLiteral(".gitignore")));
    QByteArray content;
    if (file.exists()) {
        if (!file.open(QIODevice::ReadOnly)) {
            return i18nc("@info", "The file .gitignore could not be read: %1", file.errorString());
        }
        content = file.readAll();
        file.close();
    }
    const QByteArray lineEnd = content.contains("\r\n") ? QByteArrayLiteral("\r\n") : QByteArrayLiteral("\n");
    QList<QByteArray> lines = content.split('\n');
    for (QByteArray &line : lines) {
        if (line.endsWith('\r')) {
            line.chop(1);
        }
    }
    QByteArray added;
    for (const QString &pattern : patterns) {
        if (pattern.contains(QLatin1Char('\n')) || pattern.contains(QLatin1Char('\r'))) {
            return i18nc("@info", "Names with line breaks cannot be ignored.");
        }
        const QByteArray line = pattern.toUtf8();
        if (!lines.contains(line)) {
            lines.append(line);
            added += line + lineEnd;
        }
    }
    if (added.isEmpty()) {
        return QString();
    }
    if (!content.isEmpty() && !content.endsWith('\n')) {
        added.prepend(lineEnd);
    }
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append) || file.write(added) != added.size() || !file.flush()) {
        return i18nc("@info", "The file .gitignore could not be written: %1", file.errorString());
    }
    return QString();
}

QString GitRepository::commit(const CommitRequest &request) const
{
    if (request.paths.isEmpty() && !request.wholeIndex && !request.amend) {
        return i18nc("@info", "Nothing was chosen to commit.");
    }
    // Again, though the window has checked it: .gitattributes or the settings may have changed since.
    const LfsFiles lfs = lfsFiles(existingFiles(request.paths));
    if (lfs.state != LfsState::Working) {
        return lfsProblem(lfs.paths.constFirst(), lfs.state);
    }
    const QStringList pathsFromInput{QStringLiteral("--pathspec-from-file=-"), QStringLiteral("--pathspec-file-nul")};

    QStringList arguments{QStringLiteral("commit"), QStringLiteral("--cleanup=whitespace"), QStringLiteral("--message=") + request.message};
    if (request.amend) {
        arguments << QStringLiteral("--amend");
    }

    if (request.wholeIndex) {
        if (!request.paths.isEmpty()) {
            const Result added = run(QStringList{QStringLiteral("add"), QStringLiteral("--all")} + pathsFromInput, pathList(request.paths), -1);
            if (!added.ok) {
                return added.error;
            }
        }
        const QString error = repairStagedLfsFiles({}, true);
        if (!error.isEmpty()) {
            return error;
        }
        const Result committed = run(arguments, QByteArray(), -1);
        return committed.ok ? QString() : committed.error;
    }

    const QString error = repairStagedLfsFiles(request.paths, false);
    if (!error.isEmpty()) {
        return error;
    }
    // New files have to be known to git before a commit can name them.
    if (!request.newFiles.isEmpty()) {
        const Result added = run(QStringList{QStringLiteral("add"), QStringLiteral("--intent-to-add")} + pathsFromInput, pathList(request.newFiles));
        if (!added.ok) {
            return added.error;
        }
    }
    // --only: just these paths, whatever else is staged.
    arguments << QStringLiteral("--only");
    if (!request.paths.isEmpty()) {
        arguments << pathsFromInput;
    }
    const Result committed = run(arguments, pathList(request.paths), -1);
    if (!committed.ok && !request.newFiles.isEmpty()) {
        // As before: not known to git. This does not touch the files themselves.
        run(QStringList{QStringLiteral("rm"), QStringLiteral("--cached"), QStringLiteral("--force"), QStringLiteral("--quiet")} + pathsFromInput,
            pathList(request.newFiles));
    }
    return committed.ok ? QString() : committed.error;
}

QString GitRepository::lastMessage() const
{
    const Result result = run({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--no-show-signature"), QStringLiteral("--format=%B")});
    return result.ok ? QString::fromUtf8(result.output).trimmed() : QString();
}

bool GitRepository::isLastCommitPublished() const
{
    const Result result = run({QStringLiteral("for-each-ref"), QStringLiteral("--count=1"), QStringLiteral("--contains=HEAD"), QStringLiteral("refs/remotes")});
    return result.ok && !result.output.trimmed().isEmpty();
}

QString GitRepository::preparedMessage() const
{
    QFile file(gitDirectory() + QLatin1String("/MERGE_MSG"));
    if (!file.open(QIODevice::ReadOnly)) {
        return QString();
    }
    // Lines with '#' are comments for the editor, e.g. the list of conflicts.
    QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
    lines.removeIf([](const QString &line) {
        return line.startsWith(QLatin1Char('#'));
    });
    const QString message = lines.join(QLatin1Char('\n')).trimmed();
    const QStringList conflicts = resolvedConflicts();
    if (conflicts.isEmpty()) {
        return message;
    }
    const QString title = pending() == Pending::Merge ? QStringLiteral("Merged with conflicts:") : QStringLiteral("Resolved conflicts:");
    return QString(message + QLatin1String("\n\n") + title + QLatin1Char('\n') + conflicts.join(QLatin1Char('\n'))).trimmed();
}

QStringList GitRepository::resolvedConflicts() const
{
    if (const Pending operation = pending(); operation == Pending::None || operation == Pending::Rebase) {
        return {};
    }
    struct Conflict {
        QByteArray mine; // object names, empty: this side deleted the file
        QByteArray theirs;
        QByteArray result;
        bool resolved = false; // for git
    };
    QMap<QString, Conflict> conflicts;
    // Until the commit, git remembers the versions of the conflicts that are resolved.
    for (const bool resolved : {true, false}) {
        const Result files =
            run({QStringLiteral("ls-files"), resolved ? QStringLiteral("--resolve-undo") : QStringLiteral("--unmerged"), QStringLiteral("-z")});
        const QList<QByteArray> records = files.output.split('\0');
        for (const QByteArray &record : records) {
            const qsizetype tab = record.indexOf('\t');
            const QList<QByteArray> fields = record.left(tab).split(' '); // mode, object, stage
            if (tab < 0 || fields.size() != 3) {
                continue;
            }
            Conflict &conflict = conflicts[QString::fromUtf8(record.mid(tab + 1))];
            conflict.resolved = resolved;
            if (fields.at(2) == "2") {
                conflict.mine = fields.at(1);
            } else if (fields.at(2) == "3") {
                conflict.theirs = fields.at(1);
            }
        }
    }
    conflicts.removeIf([this](const std::pair<const QString &, Conflict &> &item) {
        const Conflict &conflict = item.second;
        if (conflict.mine.isEmpty() && conflict.theirs.isEmpty()) {
            return true; // the old name of a file that both sides renamed
        }
        if (conflict.resolved) {
            return false;
        }
        // Resolved in an editor, but not marked: the commit does that. Without markers from the start are binary files
        // and those that one side deleted.
        const QString path = m_root + QLatin1Char('/') + item.first;
        QFile file(path);
        return conflict.mine.isEmpty() || conflict.theirs.isEmpty() || hasConflictMarkers(path) || !file.open(QIODevice::ReadOnly)
            || file.read(8000).contains('\0');
    });
    if (conflicts.isEmpty()) {
        return {};
    }

    const Result changed = run({QStringLiteral("diff"), QStringLiteral("--name-only"), QStringLiteral("-z")});
    const QList<QByteArray> changedFiles = changed.output.split('\0');
    const QSet<QByteArray> changedLater(changedFiles.cbegin(), changedFiles.cend());
    QStringList inIndex;
    QStringList onDisk;
    for (auto it = conflicts.cbegin(); it != conflicts.cend(); ++it) {
        if (it.key().contains(QLatin1Char('\n'))) {
            continue; // git reads the names line by line
        }
        if (it->resolved && !changedLater.contains(it.key().toUtf8())) {
            inIndex.append(it.key());
        } else if (QFileInfo::exists(m_root + QLatin1Char('/') + it.key())) {
            onDisk.append(it.key());
        }
    }
    const auto readResults = [this, &conflicts](const QStringList &paths, const QStringList &arguments, const QLatin1String &prefix) {
        if (paths.isEmpty()) {
            return;
        }
        QByteArray input;
        for (const QString &path : paths) {
            input += QString(prefix + path).toUtf8() + '\n';
        }
        const QList<QByteArray> lines = run(arguments, input).output.split('\n');
        for (qsizetype i = 0; i < paths.size() && i < lines.size(); ++i) {
            if (!lines.at(i).endsWith(" missing")) {
                conflicts[paths.at(i)].result = lines.at(i);
            }
        }
    };
    readResults(inIndex, {QStringLiteral("cat-file"), QStringLiteral("--batch-check=%(objectname)")}, QLatin1String(":0:"));
    readResults(onDisk, {QStringLiteral("hash-object"), QStringLiteral("--stdin-paths")}, QLatin1String());

    QStringList lines;
    for (auto it = conflicts.cbegin(); it != conflicts.cend(); ++it) {
        QLatin1String how("Resolved manually");
        if (it->result.isEmpty()) {
            if (!it.key().contains(QLatin1Char('\n'))) {
                how = QLatin1String("Resolved by deleting the file");
            }
        } else if (it->result == it->mine) {
            how = QLatin1String("Resolved using mine");
        } else if (it->result == it->theirs) {
            how = QLatin1String("Resolved using theirs");
        }
        lines.append(QLatin1String("- ") + QString(it.key()).replace(QLatin1Char('\n'), QLatin1Char(' ')) + QLatin1String(": ") + how);
    }
    return lines;
}

GitRepository::Version GitRepository::storedVersion(const QString &object) const
{
    const Result size = run({QStringLiteral("cat-file"), QStringLiteral("-s"), object});
    if (!size.ok) {
        return {};
    }
    Version version{true, false, size.output.trimmed().toLongLong()};
    if (version.size < MaximumPointerSize) {
        const qint64 contentSize = sizeFromPointer(run({QStringLiteral("cat-file"), QStringLiteral("blob"), object}).output);
        if (contentSize >= 0) {
            version.isPointer = true;
            version.size = contentSize;
        }
    }
    return version;
}

QString GitRepository::lfsText(const QString &path, const Version &before, const Version &after)
{
    const auto shown = [](qint64 size) {
        return QLocale().formattedDataSize(size);
    };
    QStringList lines{path};
    if (!before.exists) {
        lines << i18nc("@info %1 is a size", "New binary file in Git LFS, %1", shown(after.size));
    } else if (!after.exists) {
        lines << i18nc("@info %1 is a size", "Deleted binary file in Git LFS, %1", shown(before.size));
    } else {
        lines << i18nc("@info the sizes before and after the change", "Binary file in Git LFS, %1 → %2", shown(before.size), shown(after.size));
        if (!before.isPointer) {
            lines << i18nc("@info", "Until now it was stored in git itself. The history keeps these versions.");
        } else if (!after.isPointer) {
            lines << i18nc("@info", "There is no rule for it in .gitattributes any more: from now on it is stored in git itself.");
        }
    }
    return lines.join(QLatin1Char('\n'));
}

QString GitRepository::lfsDiff(const GitStatus::Entry &entry, DiffOf of) const
{
    const bool hasRule = !lfsFiles({entry.path}).paths.isEmpty();
    Version before;
    if (!entry.untracked) {
        before = storedVersion(QLatin1String("HEAD:") + (entry.originalPath.isEmpty() ? entry.path : entry.originalPath));
    }
    Version after;
    bool downloaded = true;
    if (of == DiffOf::Staged) {
        after = storedVersion(QLatin1Char(':') + entry.path);
    } else {
        QFile file(QDir(m_root).filePath(entry.path));
        after.exists = file.exists() && !QFileInfo(file).isDir();
        after.size = file.size();
        if (after.exists && after.size < MaximumPointerSize && file.open(QIODevice::ReadOnly)) {
            const qint64 contentSize = sizeFromPointer(file.readAll());
            if (contentSize >= 0) {
                downloaded = false;
                after.size = contentSize;
            }
        }
        after.isPointer = hasRule || !downloaded;
    }
    if ((!hasRule && !before.isPointer && !after.isPointer) || (!before.exists && !after.exists)) {
        return QString();
    }

    QStringList lines{lfsText(entry.path, before, after)};
    if (!downloaded) {
        lines << i18nc("@info", "The content is not downloaded, the file on the disk is only a pointer.");
    }
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

QString GitRepository::binaryText(const QString &path, const Version &before, const Version &after)
{
    const auto shown = [](qint64 size) {
        return QLocale().formattedDataSize(size);
    };
    QString text;
    if (!before.exists) {
        text = i18nc("@info %1 is a size", "New binary file, %1", shown(after.size));
    } else if (!after.exists) {
        text = i18nc("@info %1 is a size", "Deleted binary file, %1", shown(before.size));
    } else {
        text = i18nc("@info the sizes before and after the change", "Binary file, %1 → %2", shown(before.size), shown(after.size));
    }
    return path + QLatin1Char('\n') + text + QLatin1Char('\n');
}

QString GitRepository::binaryDiff(const GitStatus::Entry &entry, DiffOf of) const
{
    Version before;
    if (!entry.untracked && hasCommits()) {
        before = storedVersion(QLatin1String("HEAD:") + (entry.originalPath.isEmpty() ? entry.path : entry.originalPath));
    }
    Version after;
    if (of == DiffOf::Staged) {
        after = storedVersion(QLatin1Char(':') + entry.path);
    } else {
        const QFileInfo file(QDir(m_root).filePath(entry.path));
        after.exists = file.exists() && !file.isDir();
        after.size = file.size();
    }
    return binaryText(entry.path, before, after);
}

namespace
{
bool isBinaryDiff(const QByteArray &diff)
{
    // Git's messages are not translated (LC_ALL=C.UTF-8).
    static const QRegularExpression binary(QStringLiteral("^Binary files .* differ$"), QRegularExpression::MultilineOption);
    return QString::fromUtf8(diff).contains(binary);
}

QString shortened(const QByteArray &diff)
{
    constexpr qsizetype MaximumSize = 500 * 1000;
    if (diff.size() > MaximumSize) {
        return QString::fromUtf8(diff.left(MaximumSize)) + QLatin1String("\n\n") + i18nc("@info", "The rest is not shown.");
    }
    return QString::fromUtf8(diff);
}
}

QString GitRepository::diff(const GitStatus::Entry &entry, DiffOf of) const
{
    const QString lfs = lfsDiff(entry, of);
    if (!lfs.isEmpty()) {
        return lfs;
    }
    // Names with umlauts as they are, not as \303\274.
    QStringList arguments{QStringLiteral("-c"),
                          QStringLiteral("core.quotePath=false"),
                          QStringLiteral("diff"),
                          QStringLiteral("--no-color"),
                          QStringLiteral("--no-ext-diff"),
                          QStringLiteral("--find-renames")};
    if (entry.untracked) {
        // Compared with nothing; git then reports "different" as exit code 1.
        arguments << QStringLiteral("--no-index") << QStringLiteral("--") << QStringLiteral("/dev/null") << entry.path;
    } else {
        if (of == DiffOf::Staged) {
            arguments << QStringLiteral("--cached");
        } else if (hasCommits()) {
            arguments << QStringLiteral("HEAD");
        } else {
            arguments << QStringLiteral("--cached"); // before the first commit
        }
        arguments << QStringLiteral("--") << literal(entry.path);
        if (!entry.originalPath.isEmpty()) {
            arguments << literal(entry.originalPath);
        }
    }
    const Result result = run(arguments);
    if (!result.ok && result.output.isEmpty() && !entry.untracked) {
        return result.error;
    }
    return isBinaryDiff(result.output) ? binaryDiff(entry, of) : shortened(result.output);
}

QString GitRepository::diffOfCommit(const QString &hash, const GitStatus::Entry &entry) const
{
    const auto versions = [&]() {
        // The first commit has no parent, so nothing exists before it.
        return std::pair(storedVersion(hash + QLatin1String("^:") + (entry.originalPath.isEmpty() ? entry.path : entry.originalPath)),
                         storedVersion(hash + QLatin1Char(':') + entry.path));
    };
    // Compared with the first parent, as in commitDetails().
    QStringList arguments{QStringLiteral("-c"),
                          QStringLiteral("core.quotePath=false"),
                          QStringLiteral("diff-tree"),
                          QStringLiteral("-p"),
                          QStringLiteral("-M"),
                          QStringLiteral("--root"),
                          QStringLiteral("--no-commit-id"),
                          QStringLiteral("--no-color"),
                          QStringLiteral("--no-ext-diff"),
                          QStringLiteral("--diff-merges=first-parent"), // diff-tree ignores --first-parent
                          hash,
                          QStringLiteral("--"),
                          literal(entry.path)};
    if (!entry.originalPath.isEmpty()) {
        arguments << literal(entry.originalPath);
    }
    const Result result = run(arguments);
    if (!result.ok && result.output.isEmpty()) {
        return result.error;
    }
    if (isBinaryDiff(result.output)) {
        const auto [before, after] = versions();
        return binaryText(entry.path, before, after);
    }
    if (result.output.contains("version https://git-lfs")) {
        const auto [before, after] = versions();
        if (before.isPointer || after.isPointer) {
            return lfsText(entry.path, before, after) + QLatin1Char('\n');
        }
    }
    return shortened(result.output);
}
