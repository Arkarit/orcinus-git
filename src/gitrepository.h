/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITREPOSITORY_H
#define ORCINUSGIT_GITREPOSITORY_H

#include "gitstatus.h"

#include <QDateTime>
#include <QHash>
#include <QString>
#include <QStringList>

class QProcess;

/**
 * Runs git for one working tree. Every call blocks until git is done; the plugin calls the
 * status from the thread in which the file manager collects the states of the items.
 */
class GitRepository
{
public:
    /// An operation that stopped in the middle, e.g. because of conflicts.
    enum class Pending {
        None,
        Merge,
        CherryPick,
        Revert,
        Rebase,
    };

    struct Ref {
        enum Kind {
            Current, ///< the current branch, or "HEAD" when detached
            Local,
            Remote,
            Tag,
        };
        QString name;
        Kind kind = Local;
    };

    struct Commit {
        QString hash;
        QString shortHash;
        QString author;
        QDateTime date;
        QString subject;
        QList<Ref> refs;
        QStringList parents; ///< hashes; more than one for a merge
    };

    struct Branch {
        QString name; ///< "main", or "origin/main" for a remote branch
        QString localName; ///< the name a local branch for it gets: without the remote
        bool current = false;
        bool remote = false;
    };

    /// The working tree whose root is @p root (as returned by topLevel()).
    explicit GitRepository(const QString &root);

    /// @return The root of the working tree that contains @p directory, or an empty string.
    static QString topLevel(const QString &directory);

    /// Like topLevel(), but only looks for ".git" and does not start git: for the GUI thread.
    static QString findRoot(const QString &directory);

    /// Prepares @p process to run git in @p workingDirectory: plain English messages, no prompts.
    static void setUpProcess(QProcess *process, const QString &workingDirectory);

    QString root() const;

    /// @return The state of the items below @p directory (all if empty), with ignored items.
    GitStatus status(const QString &directory = QString()) const;

    enum class NewFolders {
        AsWhole, ///< a folder with only new files is one entry
        WithFiles, ///< each new file is an entry
    };
    enum class Ignored {
        LeftOut,
        Included,
    };
    /// @return The changes of the whole working tree, with the branch.
    GitStatus changes(NewFolders newFolders = NewFolders::AsWhole, Ignored ignored = Ignored::LeftOut) const;

    /// @return The last @p count commits of the current branch, the newest first.
    QList<Commit> log(int count) const;

    struct LogQuery {
        QStringList paths; ///< only commits that changed these files or folders (relative to the root); all if empty
        bool allBranches = false; ///< also the commits of other branches, remote branches and tags
        int skip = 0;
        int count = 500; ///< -1 for all
    };
    /// @return The commits of the current branch (or all), the newest first.
    QList<Commit> log(const LogQuery &query) const;

    struct CommitDetails {
        QString message; ///< the whole message
        QString authorEmail;
        QString committer;
        QDateTime committed;
        QList<GitStatus::Entry> files; ///< changed compared with the first parent; added, deleted, modified, renamed
    };
    CommitDetails commitDetails(const QString &hash) const;
    /// Writes @p path as it is in the commit @p hash to @p target, with the content of Git LFS. @return As add().
    QString saveFileAt(const QString &hash, const QString &path, const QString &target) const;

    /**
     * @return The local and remote branches, the ones with the newest commits first. Remote
     *         branches that exist locally as well are left out.
     */
    QList<Branch> branches() const;

    /// @return Whether git accepts @p name for a branch.
    bool isValidBranchName(const QString &name) const;
    /// @return Whether git accepts @p name for a tag, and no tag has it yet.
    bool isValidTagName(const QString &name) const;
    /// @return The tags, the newest first.
    QStringList tags() const;
    /// Creates a branch at @p base (a commit, branch or tag; the current commit if empty), without switching to it.
    /// @return As add().
    QString createBranch(const QString &name, const QString &base) const;
    /// Tags @p commit (the current one if empty); with a message as an annotated tag. @return As add().
    QString createTag(const QString &name, const QString &message, const QString &commit) const;

    enum class Deletion {
        OnlyMerged, ///< git refuses if commits would be lost
        Always,
    };
    /// Deletes a local branch. @return An error message, or an empty string on success.
    QString deleteBranch(const QString &name, Deletion deletion) const;

    Pending pending() const;
    /// Stops the merge (cherry-pick, revert) in progress; the files are as before it. @return As add().
    QString abortPending() const;
    /// @return The branch being merged, as git names it in its message; empty if unknown.
    QString mergingBranch() const;
    /// @return The number of commits that merging @p branch would bring into the current one.
    int commitsToMerge(const QString &branch) const;

    /// @return The folders with git's data: of this working tree, and the common one (the same
    ///         unless this is an additional worktree).
    QString gitDirectory() const;
    QString commonDirectory() const;

    /// @return The name of the current branch, or an empty string when detached.
    QString currentBranch() const;

    /// @return Whether git would refuse a plain push because the current branch has no upstream.
    bool pushNeedsUpstream() const;

    /// @return The remote to publish the current branch to, or an empty string if it is not clear.
    QString defaultPushRemote() const;

    /// @return A setting of git, or an empty string.
    QString config(const QString &key) const;

    /// @return Whether there is a commit on the current branch.
    bool hasCommits() const;

    /// A path as git's pathspec, without a meaning for '*' or a leading ':'.
    static QString literal(const QString &path);

    struct LineCount {
        int added = -1; ///< -1: unknown, or a binary file
        int removed = -1;
    };
    /// @return The changed lines since the last commit for each changed file that git knows. Files in
    ///         Git LFS are left out: git would only count the lines of the pointers.
    QHash<QString, LineCount> lineCounts() const;

    /// Whether git can hand files over to Git LFS. If not, it may commit them in full size without an error.
    enum class LfsState {
        Working,
        NotSetUp, ///< git-lfs is installed, but not configured
        NotInstalled, ///< there is no git-lfs, whether it is configured or not
    };
    /// Who uploads the files when git pushes: the hook "pre-push". Git LFS does not replace one of somebody else.
    enum class LfsHook {
        Working,
        Missing, ///< setUpLfs() installs it
        Foreign, ///< there is one, but it does not run Git LFS, as far as its text tells
    };
    struct LfsFiles {
        QStringList paths; ///< the ones a rule in .gitattributes gives to Git LFS
        LfsState state = LfsState::Working; ///< only determined if there are any
        LfsHook hook = LfsHook::Working; ///< likewise
    };
    /// @param paths Files that exist, relative to the root.
    LfsFiles lfsFiles(const QStringList &paths) const;
    LfsState lfsState() const;
    LfsHook lfsHook() const;
    /// @return Whether git knows files that belong to Git LFS.
    bool usesLfs() const;
    /// @return The number of files that are only pointers on the disk, because their content was not
    ///         downloaded. 0 if the user has chosen in git which ones to download.
    int missingLfsFiles() const;
    struct LfsLock {
        QString id; ///< of the server
        QString path;
        QString owner;
        QDateTime time;
        bool ours = false;
    };
    struct LfsLockList {
        QList<LfsLock> locks;
        QString error; ///< not empty: the server did not answer, the locks are the last known ones
    };
    /// Asks the server for the locks of all users. Never asks for a password.
    LfsLockList lfsLocks() const;
    /// @return The answer to the last lfsLocks(), without the server.
    LfsLockList cachedLfsLocks() const;
    /// @return As add().
    QString lockLfsFiles(const QStringList &paths) const;
    /// @param force Also the locks of others, and of files with changes.
    QString unlockLfsFiles(const QList<LfsLock> &locks, bool force) const;
    /// @return Whether a rule says that files have to be locked before they are changed.
    bool hasLockableFiles() const;
    /// @return What a foreign hook means, and what to do.
    QString foreignHookText() const;
    /// Configures Git LFS and its hooks for this repository. @return As add().
    QString setUpLfs() const;
    /// Adds a rule to .gitattributes: for all files of the type of @p path, or just for it if it has none.
    /// Files that git knows already count as changed then. A new .gitattributes is added, so it belongs
    /// to the next commit. @return As add().
    QString storeInLfs(const QString &path) const;
    /// @return How many files of the type of @p path git knows already.
    int versionedFilesOfType(const QString &path) const;
    /// @return A pattern for all files of the type of @p path, e.g. "*.log"; empty if it has none.
    static QString typePattern(const QString &path);
    /// @return Whether add() fails for these until setUpLfs() was called.
    bool lfsBlocksAdding(const QStringList &paths) const;
    /// @return Why @p path cannot be added or committed; empty if @p state is Working.
    QString lfsProblem(const QString &path, LfsState state) const;

    /// Makes git know new files, so they belong to the changes. @param paths Files and folders,
    /// relative to the root. @return An error message, or an empty string on success.
    QString add(const QStringList &paths) const;

    /// @return Whether @p file still has the markers git writes into a file with conflicts.
    static bool hasConflictMarkers(const QString &file);
    enum class Side {
        Mine, ///< the version of the current branch ("ours")
        Theirs, ///< the version that was merged in, or the stash ("theirs")
    };
    /// Resolves conflicts by taking one version of the whole files. @return As add().
    QString resolveWith(const QStringList &paths, Side side) const;
    /// Marks conflicts as resolved; refuses files that still have conflict markers. @return As add().
    QString markResolved(const QStringList &paths) const;

    /// @return The line for .gitignore that matches just @p path (relative to the root; a folder
    ///         ends with '/').
    static QString ignorePattern(const QString &path);

    /**
     * @return The topmost folder with only new files that contains @p path, with '/' at the end;
     *         empty if there is none.
     */
    QString newFolderOf(const QString &path) const;
    /// Appends lines to the .gitignore of the root, unless they are there. @return As add().
    QString ignore(const QStringList &patterns) const;

    /// What revert() does. The files in @c toTrash go to the trash first, so nothing is lost.
    struct RevertPlan {
        QStringList restored; ///< get their state of the last commit back, in the index and on the disk
        QStringList unadded; ///< added files that git forgets; they stay on the disk unless in @c toTrash
        QStringList toTrash; ///< files on the disk that revert() overwrites or removes, or that are deleted
    };
    /**
     * @param entries Changed files; conflicts and files git does not know are left out.
     * @param deleteAdded Added files go to the trash as well, instead of staying as untracked files.
     */
    RevertPlan revertPlan(const QList<GitStatus::Entry> &entries, bool deleteAdded) const;
    /// Git forgets these files and folders, but they stay on the disk; the next commit deletes them in the
    /// repository. @return As add().
    QString stopVersioning(const QStringList &paths) const;
    /// Undoes the changes since the last commit. Call it once the files of @c plan.toTrash are in the trash.
    /// @return As add().
    QString revert(const RevertPlan &plan) const;

    /// The stashes, the newest first. GitJob applies and pops them.
    struct Stash {
        QString commit; ///< identifies it, also when newer ones are added
        QString branch; ///< where it was made; empty when detached
        QString message; ///< the name the user gave; empty if git chose it
        QDateTime date;
    };
    QList<Stash> stashes() const;
    /// @return The name git knows a stash by, e.g. "stash@{1}"; empty if it is gone.
    QString stashRef(const QString &commit) const;
    /// @return The files of a stash as in commitDetails(), and the untracked ones in it.
    QList<GitStatus::Entry> stashFiles(const QString &commit) const;
    /// @return The commit that has the changes of @p entry, one of stashFiles(): git keeps untracked files in one of their own.
    static QString stashCommitOf(const QString &commit, const GitStatus::Entry &entry);
    /// Deletes a stash with its changes. @return As add().
    QString dropStash(const QString &commit) const;
    /**
     * Moves the changes of whole files to a new stash; all others stay as they are, also in the index.
     * @param entries Changed and untracked files from changes(), no conflicts.
     * @param name May be empty.
     * @return As add().
     */
    QString stash(const QList<GitStatus::Entry> &entries, const QString &name) const;

    struct CommitRequest {
        QString message;
        QStringList paths; ///< relative to the root; of a renamed file both names
        QStringList newFiles; ///< the ones among the paths that git does not know yet
        /**
         * false: commits exactly @c paths as they are in the working tree, whatever else is
         * staged. true: stages @c paths, then commits all that is staged; the only way to conclude
         * a merge, or to commit just the staged part of a file.
         */
        bool wholeIndex = false;
        bool amend = false; ///< replaces the last commit; then there may be no paths
    };
    /// Commits. Hooks may take any time. @return An error message, or an empty string on success.
    QString commit(const CommitRequest &request) const;

    /// @return The whole message of the last commit.
    QString lastMessage() const;

    /// @return Whether the last commit is on a remote repository already, as far as known here.
    bool isLastCommitPublished() const;

    /// @return The message git prepared for the merge (cherry-pick, revert) in progress, with resolvedConflicts().
    QString preparedMessage() const;
    /**
     * @return One line for each conflict of the operation in progress that is resolved, for the commit message, so not
     *         translated: "- a.txt: Resolved using mine". What counts is the result, however it was made. Empty during a
     *         rebase, where git swaps the sides.
     */
    QStringList resolvedConflicts() const;

    enum class DiffOf {
        WorkingTree, ///< all changes since the last commit
        Staged, ///< only the staged ones
    };
    /// @return The changes of one file as text, shortened if it is very long. For a file in Git LFS
    ///         its sizes.
    QString diff(const GitStatus::Entry &entry, DiffOf of) const;
    /// @return As diff(), what the commit @p hash changed in the file, compared with its first parent.
    /// @param entry From commitDetails().
    QString diffOfCommit(const QString &hash, const GitStatus::Entry &entry) const;

private:
    struct Result {
        bool ok = false;
        QByteArray output;
        QString error;
    };
    /// @return The files git knows that belong to Git LFS.
    QStringList trackedLfsFiles() const;
    /// @return The files among @p paths, and the ones in the folders among them that git would add.
    QStringList existingFiles(const QStringList &paths) const;
    /**
     * Replaces files that were staged in full size before Git LFS was set up by their pointers.
     * Git itself considers them up to date, and would commit them like this.
     * @param wholeIndex All staged files are committed, not just @p paths.
     */
    QString repairStagedLfsFiles(const QStringList &paths, bool wholeIndex) const;
    /// One side of a comparison.
    struct Version {
        bool exists = false;
        bool isPointer = false;
        qint64 size = 0; ///< of the content, also if this is a pointer
    };
    /// @param object As git names it, e.g. "HEAD:a.txt", or ":a.txt" for the staged one.
    Version storedVersion(const QString &object) const;
    /// @return What changed between two versions of a file in Git LFS, or of a binary file.
    static QString lfsText(const QString &path, const Version &before, const Version &after);
    static QString binaryText(const QString &path, const Version &before, const Version &after);
    /// @return What to show instead of a diff; empty if the file has nothing to do with Git LFS.
    QString lfsDiff(const GitStatus::Entry &entry, DiffOf of) const;
    /// @return The sizes of a binary file, which git can only call "different".
    QString binaryDiff(const GitStatus::Entry &entry, DiffOf of) const;
    /// The file that git runs before a push; it may not exist.
    QString prePushHook() const;
    enum class Questions {
        Allowed, ///< by the helpers of git, e.g. for a password
        Never,
    };
    /// @param timeout In milliseconds, -1 for none.
    Result run(const QStringList &arguments, const QByteArray &input = QByteArray(), int timeout = 60 * 1000, Questions questions = Questions::Allowed) const;

    QString m_root;
    QString m_indexFile; ///< used instead of the one of the repository, if not empty
};

#endif
