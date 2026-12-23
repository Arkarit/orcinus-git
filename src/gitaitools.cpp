/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitaitools.h"

#include "commitdraft.h"
#include "gitjob.h"
#include "gitoperations.h"
#include "gitpush.h"
#include "gitrepository.h"
#include "gitstatus.h"

#include <Orcinus/WindowContext>

#include <KLocalizedString>

#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QPointer>
#include <QtConcurrentRun>

#include <functional>
#include <optional>

using Orcinus::AiToolCall;
using Orcinus::AiToolInfo;

namespace
{
QJsonObject property(const QString &type, const QString &description)
{
    return {{QStringLiteral("type"), type}, {QStringLiteral("description"), description}};
}

QJsonObject pathProperty()
{
    return property(QStringLiteral("string"),
                    QStringLiteral("An absolute path in the repository (a folder or a file). Default: the folder the user's window shows."));
}

QJsonObject filesProperty(const QString &description)
{
    QJsonObject files = property(QStringLiteral("array"), description);
    files.insert(QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}});
    return files;
}

AiToolInfo tool(const QString &id,
                const QString &title,
                const QString &description,
                AiToolInfo::Kind kind,
                const QJsonObject &properties = {},
                const QStringList &required = {})
{
    AiToolInfo info(id, title, description, kind);
    QJsonObject all = properties;
    all.insert(QStringLiteral("path"), pathProperty());
    info.setProperties(all);
    info.setRequired(required);
    return info;
}

/// What a tool found out in the worker thread.
struct Answer {
    QJsonObject result;
    QString error; ///< not empty: the call failed
    QString notice; ///< for the user's conversation
    QString changed; ///< not empty: the repository changed; for the views and panels
};

/// Runs @p work in a worker thread and answers @p call with its result.
void inWorker(AiToolCall *call, const QString &root, const std::function<Answer()> &work)
{
    auto *watcher = new QFutureWatcher<Answer>(call);
    QObject::connect(watcher, &QFutureWatcher<Answer>::finished, call, [call, watcher, root]() {
        const Answer answer = watcher->result();
        watcher->deleteLater();
        if (!answer.changed.isEmpty()) {
            GitOperations::instance()->notifyChanged(root, answer.changed);
        }
        if (answer.error.isEmpty()) {
            call->finish(answer.result, answer.notice);
        } else {
            call->fail(answer.error);
        }
    });
    watcher->setFuture(QtConcurrent::run(work));
}

/// @return The canonical root of the repository the call is about; empty with @p error set.
QString rootOf(const QJsonObject &arguments, Orcinus::WindowContext *context, QString *error)
{
    QString path = arguments.value(QLatin1String("path")).toString();
    if (path.isEmpty()) {
        const QUrl url = context ? context->url() : QUrl();
        path = url.isLocalFile() ? url.toLocalFile() : QString();
        if (path.isEmpty()) {
            *error = QStringLiteral("The user's window shows no local folder; give \"path\".");
            return QString();
        }
    }
    if (!QDir::isAbsolutePath(path)) {
        *error = QStringLiteral("\"path\" must be an absolute path.");
        return QString();
    }
    const QFileInfo info(path);
    if (!info.exists()) {
        *error = QStringLiteral("%1 does not exist.").arg(path);
        return QString();
    }
    const QString root = GitRepository::findRoot(info.isDir() ? info.absoluteFilePath() : info.absolutePath());
    if (root.isEmpty()) {
        *error = QStringLiteral("%1 is not in a Git repository.").arg(path);
        return QString();
    }
    return QDir(root).canonicalPath();
}

/// @return The files of @p list relative to @p root; nullopt with @p error set if one is outside.
std::optional<QStringList> relativeFiles(const QJsonArray &list, const QString &root, QString *error)
{
    QStringList result;
    const QDir rootDir(root);
    for (const QJsonValue &value : list) {
        const QString file = value.toString();
        if (file.isEmpty()) {
            *error = QStringLiteral("\"files\" must hold paths.");
            return std::nullopt;
        }
        QString absolute = QDir::isAbsolutePath(file) ? QDir::cleanPath(file) : QDir::cleanPath(root + QLatin1Char('/') + file);
        // Through a symbolic link to the repository, as the window may show it; also for deleted files.
        const QFileInfo info(absolute);
        const QString folder = QFileInfo(info.absolutePath()).canonicalFilePath();
        if (!folder.isEmpty()) {
            absolute = folder + QLatin1Char('/') + info.fileName();
        }
        const QString relative = rootDir.relativeFilePath(absolute);
        if (relative.isEmpty() || relative == QLatin1String(".") || relative == QLatin1String("..") || relative.startsWith(QLatin1String("../"))
            || QDir::isAbsolutePath(relative)) {
            *error = QStringLiteral("%1 is not inside the repository %2.").arg(file, root);
            return std::nullopt;
        }
        result.append(relative);
    }
    return result;
}

QString stateName(const GitStatus::Entry &entry)
{
    if (entry.untracked) {
        return QStringLiteral("not versioned");
    }
    switch (entry.version) {
    case KVersionControlPlugin::AddedVersion:
        return QStringLiteral("added");
    case KVersionControlPlugin::RemovedVersion:
        return QStringLiteral("deleted");
    case KVersionControlPlugin::ConflictingVersion:
        return QStringLiteral("conflict");
    case KVersionControlPlugin::IgnoredVersion:
        return QStringLiteral("ignored");
    default:
        return entry.originalPath.isEmpty() ? QStringLiteral("modified") : QStringLiteral("renamed");
    }
}

QString pendingName(GitRepository::Pending pending)
{
    switch (pending) {
    case GitRepository::Pending::None:
        return QString();
    case GitRepository::Pending::Merge:
        return QStringLiteral("merge");
    case GitRepository::Pending::CherryPick:
        return QStringLiteral("cherry-pick");
    case GitRepository::Pending::Revert:
        return QStringLiteral("revert");
    case GitRepository::Pending::Rebase:
        return QStringLiteral("rebase");
    }
    return QString();
}

Answer status(const QString &root)
{
    const GitRepository repository(root);
    const GitStatus changes = repository.changes();
    const GitStatus::Branch branch = changes.branch();
    QJsonArray entries;
    const QList<GitStatus::Entry> sorted = changes.sortedEntries();
    for (const GitStatus::Entry &entry : sorted) {
        if (entries.size() >= GitAiTools::MaxEntries) {
            break;
        }
        QJsonObject item{{QStringLiteral("path"), entry.path}, {QStringLiteral("state"), stateName(entry)}};
        if (!entry.originalPath.isEmpty()) {
            item.insert(QStringLiteral("from"), entry.originalPath);
        }
        entries.append(item);
    }
    QJsonObject result{{QStringLiteral("root"), root},
                       {QStringLiteral("branch"), branch.shownName()},
                       {QStringLiteral("changes"), entries},
                       {QStringLiteral("changeCount"), int(sorted.size())}};
    if (!branch.upstream.isEmpty()) {
        result.insert(QStringLiteral("upstream"), branch.upstream);
        result.insert(QStringLiteral("ahead"), branch.ahead);
        result.insert(QStringLiteral("behind"), branch.behind);
    }
    if (const QString pending = pendingName(repository.pending()); !pending.isEmpty()) {
        result.insert(QStringLiteral("pending"), pending);
    }
    if (sorted.size() > GitAiTools::MaxEntries) {
        result.insert(QStringLiteral("note"), QStringLiteral("Only the first %1 changes are listed.").arg(GitAiTools::MaxEntries));
    }
    return {result, {}, {}, {}};
}

Answer diff(const QString &root, const QStringList &files)
{
    const GitRepository repository(root);
    const QList<GitStatus::Entry> entries = repository.changes().sortedEntries();
    QString text;
    bool shortened = false;
    int count = 0;
    for (const GitStatus::Entry &entry : entries) {
        if (!files.isEmpty() && !files.contains(entry.path) && !files.contains(entry.originalPath)) {
            continue;
        }
        if (entry.version == KVersionControlPlugin::IgnoredVersion) {
            continue;
        }
        ++count;
        const QString part = repository.diff(entry, GitRepository::DiffOf::WorkingTree);
        if (text.size() + part.size() > GitAiTools::MaxDiff) {
            shortened = true;
            break;
        }
        text += part;
        if (!text.endsWith(QLatin1Char('\n'))) {
            text += QLatin1Char('\n');
        }
    }
    QJsonObject result{{QStringLiteral("diff"), text}, {QStringLiteral("files"), count}};
    if (shortened) {
        result.insert(QStringLiteral("note"), QStringLiteral("Shortened: ask for fewer files."));
    }
    return {result, {}, {}, {}};
}

Answer log(const QString &root, int count)
{
    const GitRepository repository(root);
    QJsonArray commits;
    const QList<GitRepository::Commit> list = repository.log(count);
    for (const GitRepository::Commit &commit : list) {
        QJsonArray refs;
        for (const GitRepository::Ref &ref : commit.refs) {
            refs.append(ref.name);
        }
        QJsonObject item{{QStringLiteral("hash"), commit.shortHash},
                         {QStringLiteral("author"), commit.author},
                         {QStringLiteral("date"), commit.date.toString(Qt::ISODate)},
                         {QStringLiteral("subject"), commit.subject}};
        if (!refs.isEmpty()) {
            item.insert(QStringLiteral("refs"), refs);
        }
        commits.append(item);
    }
    return {{{QStringLiteral("commits"), commits}}, {}, {}, {}};
}

Answer branches(const QString &root)
{
    const GitRepository repository(root);
    QJsonArray list;
    const QList<GitRepository::Branch> all = repository.branches();
    for (const GitRepository::Branch &branch : all) {
        QJsonObject item{{QStringLiteral("name"), branch.name}};
        if (branch.current) {
            item.insert(QStringLiteral("current"), true);
        }
        if (branch.remote) {
            item.insert(QStringLiteral("remote"), true);
        }
        list.append(item);
    }
    return {{{QStringLiteral("branches"), list}}, {}, {}, {}};
}

Answer lfsStatus(const QString &root)
{
    const GitRepository repository(root);
    QString state;
    switch (repository.lfsState()) {
    case GitRepository::LfsState::Working:
        state = QStringLiteral("set up");
        break;
    case GitRepository::LfsState::NotSetUp:
        state = QStringLiteral("installed, but not set up");
        break;
    case GitRepository::LfsState::NotInstalled:
        state = QStringLiteral("not installed");
        break;
    }
    QJsonArray locks;
    const GitRepository::LfsLockList known = repository.cachedLfsLocks();
    for (const GitRepository::LfsLock &lock : known.locks) {
        locks.append(QJsonObject{{QStringLiteral("path"), lock.path}, {QStringLiteral("owner"), lock.owner}, {QStringLiteral("mine"), lock.ours}});
    }
    return {{{QStringLiteral("usesLfs"), repository.usesLfs()},
             {QStringLiteral("gitLfs"), state},
             {QStringLiteral("filesNotDownloaded"), repository.missingLfsFiles()},
             {QStringLiteral("knownLocks"), locks}},
            {},
            {},
            {}};
}

Answer add(const QString &root, const QStringList &files)
{
    const GitRepository repository(root);
    if (repository.lfsBlocksAdding(files)) {
        return {{}, QStringLiteral("Git LFS is not set up in this repository, and these files belong to it. Ask the user to set it up (Git menu)."), {}, {}};
    }
    const QString error = repository.add(files);
    if (!error.isEmpty()) {
        return {{}, error, {}, {}};
    }
    return {{{QStringLiteral("added"), QJsonArray::fromStringList(files)}},
            {},
            i18ncp("@info", "Added %1 file to Git.", "Added %1 files to Git.", files.size()),
            i18nc("@info", "Added to Git")};
}

Answer commit(const QString &root, const QString &message, const QStringList &files, bool amend)
{
    const GitRepository repository(root);
    if (amend && repository.isLastCommitPublished()) {
        return {{}, QStringLiteral("The last commit is on the remote already; it cannot be amended."), {}, {}};
    }
    GitRepository::CommitRequest request;
    request.message = message;
    request.paths = files;
    request.amend = amend;
    const QList<GitStatus::Entry> entries = repository.changes().entries();
    for (const GitStatus::Entry &entry : entries) {
        if (entry.untracked && files.contains(entry.path)) {
            request.newFiles.append(entry.path);
        }
    }
    if (!request.newFiles.isEmpty() && repository.lfsBlocksAdding(request.newFiles)) {
        return {{}, QStringLiteral("Git LFS is not set up in this repository, and some files belong to it. Ask the user to set it up (Git menu)."), {}, {}};
    }
    const QString error = repository.commit(request);
    if (!error.isEmpty()) {
        return {{}, error, {}, {}};
    }
    const QList<GitRepository::Commit> last = repository.log(1);
    const QString hash = last.isEmpty() ? QString() : last.constFirst().shortHash;
    return {{{QStringLiteral("committed"), true}, {QStringLiteral("hash"), hash}},
            {},
            i18nc("@info %1 is a commit's short hash, %2 its first line", "Committed %1: %2", hash, message.section(QLatin1Char('\n'), 0, 0)),
            i18nc("@info", "Committed")};
}

Answer storeInLfs(const QString &root, const QStringList &files)
{
    const GitRepository repository(root);
    QStringList patterns;
    for (const QString &file : files) {
        const QString error = repository.storeInLfs(file);
        if (!error.isEmpty()) {
            return {{}, error, {}, {}};
        }
        patterns.append(GitRepository::typePattern(file));
    }
    patterns.removeDuplicates();
    return {{{QStringLiteral("rules"), QJsonArray::fromStringList(patterns)}, {QStringLiteral("note"), QStringLiteral(".gitattributes changed; commit it.")}},
            {},
            i18nc("@info %1 is a list of file patterns", "Stored in Git LFS from now on: %1", patterns.join(QStringLiteral(", "))),
            i18nc("@info", "Git LFS rules changed")};
}

Answer lock(const QString &root, const QStringList &files, bool unlock)
{
    const GitRepository repository(root);
    if (!unlock) {
        const QString error = repository.lockLfsFiles(files);
        if (!error.isEmpty()) {
            return {{}, error, {}, {}};
        }
        return {{{QStringLiteral("locked"), QJsonArray::fromStringList(files)}},
                {},
                i18ncp("@info", "Locked %1 file in Git LFS.", "Locked %1 files in Git LFS.", files.size()),
                i18nc("@info", "Locked")};
    }
    const GitRepository::LfsLockList all = repository.lfsLocks();
    QList<GitRepository::LfsLock> mine;
    for (const GitRepository::LfsLock &lock : all.locks) {
        if (files.contains(lock.path)) {
            if (!lock.ours) {
                return {{}, QStringLiteral("%1 is locked by %2; only they can unlock it.").arg(lock.path, lock.owner), {}, {}};
            }
            mine.append(lock);
        }
    }
    if (mine.isEmpty()) {
        return {{}, all.error.isEmpty() ? QStringLiteral("None of these files is locked.") : all.error, {}, {}};
    }
    const QString error = repository.unlockLfsFiles(mine, false);
    if (!error.isEmpty()) {
        return {{}, error, {}, {}};
    }
    return {{{QStringLiteral("unlocked"), int(mine.size())}},
            {},
            i18ncp("@info", "Unlocked %1 file in Git LFS.", "Unlocked %1 files in Git LFS.", mine.size()),
            i18nc("@info", "Unlocked")};
}

/// Answers @p call when the job of @p root ends; fails at once if none runs.
void answerWithJob(AiToolCall *call, const QString &root, const QString &notStarted)
{
    GitJob *job = GitOperations::instance()->job(root);
    if (!job) {
        call->fail(notStarted);
        return;
    }
    QObject::connect(job, &KJob::finished, call, [call, job]() {
        if (job->error() == KJob::KilledJobError) {
            call->fail(QStringLiteral("The user cancelled it."));
        } else if (job->error()) {
            call->fail(job->errorString().isEmpty() ? job->errorText() : job->errorString());
        } else {
            call->finish({{QStringLiteral("done"), true}, {QStringLiteral("message"), job->successMessage()}}, job->successMessage());
        }
    });
}
}

QList<AiToolInfo> GitAiTools::tools()
{
    using Kind = AiToolInfo::Kind;
    const QString files = QStringLiteral("Files, absolute or relative to the root of the repository.");
    QList<AiToolInfo> list{
        tool(QStringLiteral("status"),
             i18nc("@label AI tool", "Show the status"),
             QStringLiteral("The branch, its upstream with commits ahead and behind, an operation in progress (merge, rebase, …) and the changed "
                            "files with their state (modified, added, deleted, renamed, conflict, not versioned)."),
             Kind::Read),
        tool(QStringLiteral("diff"),
             i18nc("@label AI tool", "Show the changes"),
             QStringLiteral("The changes since the last commit as a unified diff, of all changed files or of the given ones. Files in Git LFS show "
                            "their sizes. Shortened after about 100000 characters."),
             Kind::Read,
             {{QStringLiteral("files"), filesProperty(files + QStringLiteral(" Default: all changed files."))}}),
        tool(QStringLiteral("log"),
             i18nc("@label AI tool", "Show the log"),
             QStringLiteral("The newest commits of the current branch: short hash, author, date, first line, branches and tags."),
             Kind::Read,
             {{QStringLiteral("count"), property(QStringLiteral("integer"), QStringLiteral("How many, 1 to 200. Default: 20."))}}),
        tool(QStringLiteral("branches"), i18nc("@label AI tool", "List the branches"), QStringLiteral("The local and remote branches."), Kind::Read),
        tool(QStringLiteral("lfs_status"),
             i18nc("@label AI tool", "Show the state of Git LFS"),
             QStringLiteral("Whether the repository uses Git LFS and it is set up, how many of its files are not downloaded, and the locks "
                            "known from the last look at the server."),
             Kind::Read),
        tool(QStringLiteral("add"),
             i18nc("@label AI tool", "Add files to Git"),
             QStringLiteral("Puts files that are not versioned under version control (git add), so they belong to the changes."),
             Kind::LocalChange,
             {{QStringLiteral("files"), filesProperty(files)}},
             {QStringLiteral("files")}),
        tool(QStringLiteral("commit"),
             i18nc("@label AI tool", "Commit"),
             QStringLiteral("Commits exactly the given files as they are in the working tree, whatever else is staged; files that are not "
                            "versioned yet are added. The message: a short first line, an empty line, then the description."),
             Kind::LocalChange,
             {{QStringLiteral("message"), property(QStringLiteral("string"), QStringLiteral("The commit message."))},
              {QStringLiteral("files"), filesProperty(files)},
              {QStringLiteral("amend"),
               property(QStringLiteral("boolean"), QStringLiteral("Replace the last commit (only if it is not pushed yet). Default: false."))}},
             {QStringLiteral("message"), QStringLiteral("files")}),
        tool(QStringLiteral("set_commit_message"),
             i18nc("@label AI tool", "Suggest a commit message"),
             QStringLiteral("Puts a commit message into the message field of the Git panel and the commit window, for the user to read, "
                            "change and commit. Replaces what the field holds; commits nothing. The message: a short first line, an empty "
                            "line, then the description."),
             Kind::Read,
             {{QStringLiteral("message"), property(QStringLiteral("string"), QStringLiteral("The commit message."))}},
             {QStringLiteral("message")}),
        tool(QStringLiteral("create_branch"),
             i18nc("@label AI tool", "Create a branch"),
             QStringLiteral("Creates a branch at the current commit and switches to it; the changes stay."),
             Kind::LocalChange,
             {{QStringLiteral("name"), property(QStringLiteral("string"), QStringLiteral("The name of the new branch."))}},
             {QStringLiteral("name")}),
        tool(QStringLiteral("switch_branch"),
             i18nc("@label AI tool", "Switch the branch"),
             QStringLiteral("Switches to a local branch, or to a new local one for a remote branch (\"origin/x\"). Git refuses if changes would "
                            "be lost."),
             Kind::LocalChange,
             {{QStringLiteral("name"), property(QStringLiteral("string"), QStringLiteral("The branch, as the tool branches lists it."))}},
             {QStringLiteral("name")}),
        tool(QStringLiteral("lfs_track"),
             i18nc("@label AI tool", "Store files in Git LFS"),
             QStringLiteral("Adds a rule to .gitattributes so that all files of the type of each given file are stored in Git LFS (e.g. *.psd). "
                            "Versioned files of that type count as changed then; commit them together with .gitattributes."),
             Kind::LocalChange,
             {{QStringLiteral("files"), filesProperty(files)}},
             {QStringLiteral("files")}),
        tool(QStringLiteral("fetch"),
             i18nc("@label AI tool", "Fetch"),
             QStringLiteral("Fetches the commits of the remote repositories without changing the working tree."),
             Kind::Remote),
        tool(QStringLiteral("pull"), i18nc("@label AI tool", "Pull"), QStringLiteral("Fetches and merges the upstream of the current branch."), Kind::Remote),
        tool(QStringLiteral("push"),
             i18nc("@label AI tool", "Push"),
             QStringLiteral("Pushes the current branch to its remote; a new branch is published there. The user may be asked in a dialog."),
             Kind::Remote),
        tool(QStringLiteral("lfs_lock"),
             i18nc("@label AI tool", "Lock files"),
             QStringLiteral("Locks files of Git LFS on the server, so others cannot push changes to them."),
             Kind::Remote,
             {{QStringLiteral("files"), filesProperty(files)}},
             {QStringLiteral("files")}),
        tool(QStringLiteral("lfs_unlock"),
             i18nc("@label AI tool", "Unlock files"),
             QStringLiteral("Removes the user's own locks of files of Git LFS on the server."),
             Kind::Remote,
             {{QStringLiteral("files"), filesProperty(files)}},
             {QStringLiteral("files")}),
    };
    return list;
}

void GitAiTools::call(AiToolCall *call, Orcinus::WindowContext *context)
{
    const QString id = call->toolId();
    const QJsonObject arguments = call->arguments();
    QString error;
    const QString root = rootOf(arguments, context, &error);
    if (root.isEmpty()) {
        call->fail(error);
        return;
    }
    std::optional<QStringList> files;
    if (arguments.contains(QLatin1String("files"))) {
        files = relativeFiles(arguments.value(QLatin1String("files")).toArray(), root, &error);
        if (!files) {
            call->fail(error);
            return;
        }
    }
    // Also set_commit_message: it changes the draft of the user's commit, nothing in the repository.
    const bool reads = id == QLatin1String("status") || id == QLatin1String("diff") || id == QLatin1String("log") || id == QLatin1String("branches")
        || id == QLatin1String("lfs_status") || id == QLatin1String("set_commit_message");
    if (!reads && GitOperations::instance()->isRunning(root)) {
        call->fail(QStringLiteral("A Git operation is running in this repository; try again when it has ended."));
        return;
    }
    QWidget *window = context ? context->window() : nullptr;

    if (id == QLatin1String("status")) {
        inWorker(call, root, [root]() {
            return status(root);
        });
    } else if (id == QLatin1String("diff")) {
        inWorker(call, root, [root, files = files.value_or(QStringList())]() {
            return diff(root, files);
        });
    } else if (id == QLatin1String("log")) {
        const int count = qBound(1, arguments.value(QLatin1String("count")).toInt(20), 200);
        inWorker(call, root, [root, count]() {
            return log(root, count);
        });
    } else if (id == QLatin1String("branches")) {
        inWorker(call, root, [root]() {
            return branches(root);
        });
    } else if (id == QLatin1String("lfs_status")) {
        inWorker(call, root, [root]() {
            return lfsStatus(root);
        });
    } else if (id == QLatin1String("add") || id == QLatin1String("lfs_track") || id == QLatin1String("lfs_lock") || id == QLatin1String("lfs_unlock")) {
        if (files->isEmpty()) {
            call->fail(QStringLiteral("\"files\" is empty."));
            return;
        }
        inWorker(call, root, [root, id, files = *files]() {
            if (id == QLatin1String("add")) {
                return add(root, files);
            }
            if (id == QLatin1String("lfs_track")) {
                return storeInLfs(root, files);
            }
            return lock(root, files, id == QLatin1String("lfs_unlock"));
        });
    } else if (id == QLatin1String("commit")) {
        const QString message = arguments.value(QLatin1String("message")).toString().trimmed();
        const bool amend = arguments.value(QLatin1String("amend")).toBool();
        if (message.isEmpty()) {
            call->fail(QStringLiteral("The message is empty."));
            return;
        }
        if (files->isEmpty() && !amend) {
            call->fail(QStringLiteral("\"files\" is empty."));
            return;
        }
        inWorker(call, root, [root, message, files = *files, amend]() {
            return commit(root, message, files, amend);
        });
    } else if (id == QLatin1String("set_commit_message")) {
        // Without the empty lines and spaces around it, as the commit takes it.
        const QString message = arguments.value(QLatin1String("message")).toString().trimmed();
        if (message.isEmpty()) {
            call->fail(QStringLiteral("The message is empty."));
            return;
        }
        CommitDraft *draft = CommitDraft::of(root);
        const bool replaced = !draft->message().trimmed().isEmpty() && draft->message().trimmed() != message;
        draft->setMessage(message);
        call->finish({{QStringLiteral("root"), root}, {QStringLiteral("replaced"), replaced}},
                     i18nc("@info %1 is the first line of a commit message", "Commit message suggested: %1", message.section(QLatin1Char('\n'), 0, 0)));
    } else if (id == QLatin1String("create_branch") || id == QLatin1String("switch_branch")) {
        const QString name = arguments.value(QLatin1String("name")).toString().trimmed();
        const bool create = id == QLatin1String("create_branch");
        if (create && !GitRepository(root).isValidBranchName(name)) {
            call->fail(QStringLiteral("Git does not accept \"%1\" as the name of a branch.").arg(name));
            return;
        }
        if (name.isEmpty()) {
            call->fail(QStringLiteral("\"name\" is empty."));
            return;
        }
        const QStringList jobArguments = create ? QStringList{QStringLiteral("--create"), name} : QStringList{name};
        GitOperations::instance()->start(GitJob::Operation::SwitchBranch, root, jobArguments, window);
        answerWithJob(call, root, QStringLiteral("The branch could not be switched."));
    } else if (id == QLatin1String("fetch") || id == QLatin1String("pull")) {
        GitOperations::instance()->start(id == QLatin1String("fetch") ? GitJob::Operation::Fetch : GitJob::Operation::Pull, root, {}, window);
        answerWithJob(call, root, QStringLiteral("It could not be started."));
    } else if (id == QLatin1String("push")) {
        // With the questions of the menu's Push (a new branch, a foreign pre-push hook).
        startPush(root, window);
        answerWithJob(call, root, QStringLiteral("The push did not start: the user cancelled it, or it is not possible (see the dialog)."));
    } else {
        call->fail(QStringLiteral("Unknown tool."));
    }
}
