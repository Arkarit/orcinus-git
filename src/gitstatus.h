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
    };

    /// The branch, from the headers of `git status --branch`.
    struct Branch {
        QString name; ///< empty when detached
        QString commit; ///< empty before the first commit
        QString upstream; ///< empty without one
        bool upstreamExists = false; ///< false if the upstream branch was deleted
        int ahead = 0;
        int behind = 0;
    };

    /// Parses the output of `git status --porcelain=v2 -z`, also with --ignored and --branch.
    static GitStatus parse(const QByteArray &output);

    /**
     * @return The state of the item at @p path (relative to the root). A folder that git does not
     *         report itself shows the most important change below it: a conflict, then unstaged
     *         changes (including new files), then staged ones; NormalVersion if nothing changed.
     */
    ItemVersion versionOf(const QString &path, bool isDir) const;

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
