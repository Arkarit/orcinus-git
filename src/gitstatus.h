/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITSTATUS_H
#define ORCINUSGIT_GITSTATUS_H

#include <Dolphin/KVersionControlPlugin>

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>

/**
 * The state of the files of a working tree, from `git status --porcelain=v2 -z`.
 *
 * Paths are relative to the root of the working tree, with '/' as separator; folders that git
 * reports as a whole (untracked or ignored) end with '/'.
 *
 * The states do not tell staged from unstaged changes: the user chooses what to commit in the
 * commit dialog, not beforehand. A changed file is LocallyModifiedUnstagedVersion, whose icon
 * differs from the one of an added file. Entries still know what is staged (in a terminal).
 */
class GitStatus
{
public:
    using ItemVersion = KVersionControlPlugin::ItemVersion;

    struct Entry {
        QString path;
        ItemVersion version = KVersionControlPlugin::NormalVersion;
        bool staged = false; ///< has changes in the index
        bool unstaged = false; ///< has changes in the working tree that are not in the index
        bool untracked = false;
        QString originalPath; ///< of a renamed or copied file

        /// Whether only a part of the changes is staged, so a commit could take just that part.
        /// New, renamed and deleted files are always taken as a whole.
        bool isPartlyStaged() const;
    };

    /// The branch, from the headers of `git status --branch`.
    struct Branch {
        QString name; ///< empty when detached
        QString commit; ///< empty before the first commit
        QString upstream; ///< empty without one
        bool upstreamExists = false; ///< false if the upstream branch was deleted
        int ahead = 0;
        int behind = 0;

        QString shownName() const; ///< the name, or the commit when detached
        QString aheadBehind() const; ///< the commits to push and to pull, e.g. "↑2 ↓0"
    };

    /// Parses the output of `git status --porcelain=v2 -z`, also with --ignored and --branch.
    static GitStatus parse(const QByteArray &output);

    /**
     * @return The state of the item at @p path (relative to the root). A folder that git does not
     *         report itself shows the most important change below it: a conflict, then any
     *         other change; NormalVersion if nothing changed. Untracked files count only with
     *         @p untrackedMarksFolders, which also marks wholly untracked folders as modified.
     */
    ItemVersion versionOf(const QString &path, bool isDir, bool untrackedMarksFolders = false) const;

    /// @return The state of @p entry as a word for lists, e.g. "Added", as TortoiseGit names it.
    static QString stateText(const Entry &entry);

    /// @return Whether @p path is @p folder or below it; both relative to the root, with or without '/' at the end.
    static bool isBelow(const QString &path, const QString &folder);

    QList<Entry> entries() const;
    /// The entries in the order of their paths.
    QList<Entry> sortedEntries() const;
    bool isEmpty() const;
    Branch branch() const;

private:
    QHash<QString, Entry> m_entries;
    Branch m_branch;
};

#endif
