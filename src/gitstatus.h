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
        bool untracked = false;
    };

    /// Parses the output of `git status --porcelain=v2 -z --ignored`.
    static GitStatus parse(const QByteArray &output);

    /**
     * @return The state of the item at @p path (relative to the root). A folder that git does not
     *         report itself shows the most important change below it: a conflict, then unstaged
     *         changes (including new files), then staged ones; NormalVersion if nothing changed.
     */
    ItemVersion versionOf(const QString &path, bool isDir) const;

    QList<Entry> entries() const;
    bool isEmpty() const;

private:
    QHash<QString, Entry> m_entries;
};

#endif
