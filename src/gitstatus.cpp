/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitstatus.h"

#include <KLocalizedString>

#include <algorithm>

namespace
{
using ItemVersion = KVersionControlPlugin::ItemVersion;

/// The state of an ordinary or renamed entry from its two-letter code XY (index, working tree).
GitStatus::Entry changedEntry(const QByteArray &xy)
{
    GitStatus::Entry entry;
    const char index = xy.size() > 0 ? xy.at(0) : '.';
    const char workTree = xy.size() > 1 ? xy.at(1) : '.';
    entry.staged = index != '.';
    entry.unstaged = workTree != '.';
    if (index == 'D' || workTree == 'D') {
        entry.version = KVersionControlPlugin::RemovedVersion;
    } else if (index == 'A' || index == 'C' || workTree == 'A') { // the last one: git add --intent-to-add
        entry.version = KVersionControlPlugin::AddedVersion;
    } else {
        entry.version = KVersionControlPlugin::LocallyModifiedUnstagedVersion;
    }
    return entry;
}

/// "# branch.head main" and its relatives.
void parseHeader(const QByteArray &record, GitStatus::Branch *branch)
{
    const qsizetype space = record.indexOf(' ', 2);
    if (space < 0) {
        return;
    }
    const QByteArray key = record.mid(2, space - 2);
    const QByteArray value = record.mid(space + 1);
    if (key == "branch.oid" && value != "(initial)") {
        branch->commit = QString::fromLatin1(value);
    } else if (key == "branch.head" && value != "(detached)") {
        branch->name = QString::fromUtf8(value);
    } else if (key == "branch.upstream") {
        branch->upstream = QString::fromUtf8(value);
    } else if (key == "branch.ab") { // +1 -2
        const QList<QByteArray> counts = value.split(' ');
        if (counts.size() == 2) {
            branch->upstreamExists = true;
            branch->ahead = counts.at(0).mid(1).toInt();
            branch->behind = counts.at(1).mid(1).toInt();
        }
    }
}

/// Rank of a state for a folder: the higher, the more it matters; 0 does not mark it.
int folderRank(const GitStatus::Entry &entry, bool untrackedMarksFolders)
{
    switch (entry.version) {
    case KVersionControlPlugin::ConflictingVersion:
        return 2;
    case KVersionControlPlugin::IgnoredVersion:
        return 0;
    case KVersionControlPlugin::UnversionedVersion:
        return untrackedMarksFolders ? 1 : 0;
    default:
        return 1;
    }
}
}

bool GitStatus::Entry::isPartlyStaged() const
{
    return staged && unstaged && version == KVersionControlPlugin::LocallyModifiedUnstagedVersion && originalPath.isEmpty();
}

QString GitStatus::Branch::shownName() const
{
    return name.isEmpty() ? i18nc("@info Git: HEAD is not on a branch, %1 is a commit", "Detached at %1", commit.left(8)) : name;
}

QString GitStatus::Branch::aheadBehind() const
{
    return QStringLiteral("↑%1 ↓%2").arg(ahead).arg(behind);
}

bool GitStatus::isBelow(const QString &path, const QString &folder)
{
    if (path == folder) {
        return true;
    }
    return path.startsWith(folder.endsWith(QLatin1Char('/')) ? folder : folder + QLatin1Char('/'));
}

QString GitStatus::stateText(const Entry &entry)
{
    switch (entry.version) {
    case KVersionControlPlugin::UnversionedVersion:
        return i18nc("@item:intable git file state", "Unknown");
    case KVersionControlPlugin::AddedVersion:
        return i18nc("@item:intable git file state", "Added");
    case KVersionControlPlugin::RemovedVersion:
        return i18nc("@item:intable git file state", "Deleted");
    case KVersionControlPlugin::ConflictingVersion:
        return i18nc("@item:intable git file state", "Conflict");
    case KVersionControlPlugin::IgnoredVersion:
        return i18nc("@item:intable git file state", "Ignored");
    default:
        return entry.originalPath.isEmpty() ? i18nc("@item:intable git file state", "Modified") : i18nc("@item:intable git file state", "Renamed");
    }
}

GitStatus GitStatus::parse(const QByteArray &output)
{
    GitStatus status;
    const QList<QByteArray> records = output.split('\0');
    for (qsizetype i = 0; i < records.size(); ++i) {
        const QByteArray &record = records.at(i);
        if (record.size() < 2) {
            continue;
        }
        Entry entry;
        QByteArray path;
        switch (record.at(0)) {
        case '1': { // 1 XY sub mH mI mW hH hI path
            const QList<QByteArray> fields = record.split(' ');
            if (fields.size() < 9) {
                continue;
            }
            entry = changedEntry(fields.at(1));
            path = fields.mid(8).join(' '); // the path may contain spaces
            break;
        }
        case '2': { // 2 XY sub mH mI mW hH hI Xscore path, then the original path as its own record
            const QList<QByteArray> fields = record.split(' ');
            if (fields.size() < 10) {
                continue;
            }
            entry = changedEntry(fields.at(1));
            path = fields.mid(9).join(' ');
            if (++i < records.size()) {
                entry.originalPath = QString::fromUtf8(records.at(i));
            }
            break;
        }
        case 'u': { // u XY sub m1 m2 m3 mW h1 h2 h3 path
            const QList<QByteArray> fields = record.split(' ');
            if (fields.size() < 11) {
                continue;
            }
            entry.version = KVersionControlPlugin::ConflictingVersion;
            entry.staged = true;
            entry.unstaged = true;
            path = fields.mid(10).join(' ');
            break;
        }
        case '#':
            parseHeader(record, &status.m_branch);
            continue;
        case '?':
            entry.version = KVersionControlPlugin::UnversionedVersion;
            entry.untracked = true;
            path = record.mid(2);
            break;
        case '!':
            entry.version = KVersionControlPlugin::IgnoredVersion;
            path = record.mid(2);
            break;
        default:
            continue;
        }
        entry.path = QString::fromUtf8(path);
        status.m_entries.insert(entry.path, entry);
    }
    return status;
}

KVersionControlPlugin::ItemVersion GitStatus::versionOf(const QString &path, bool isDir, bool untrackedMarksFolders) const
{
    const auto marked = [isDir, untrackedMarksFolders](KVersionControlPlugin::ItemVersion version) {
        return isDir && untrackedMarksFolders && version == KVersionControlPlugin::UnversionedVersion ? KVersionControlPlugin::LocallyModifiedUnstagedVersion
                                                                                                      : version;
    };
    const auto exact = m_entries.constFind(isDir ? path + QLatin1Char('/') : path);
    if (exact != m_entries.constEnd()) {
        return marked(exact->version);
    }
    if (!isDir) {
        const auto file = m_entries.constFind(path);
        if (file != m_entries.constEnd()) {
            return file->version;
        }
    }

    // Inside a folder that git reports as a whole (untracked or ignored)?
    for (qsizetype slash = path.indexOf(QLatin1Char('/')); slash >= 0; slash = path.indexOf(QLatin1Char('/'), slash + 1)) {
        const auto folder = m_entries.constFind(path.left(slash + 1));
        if (folder != m_entries.constEnd()) {
            return marked(folder->version);
        }
    }

    if (isDir) {
        const QString prefix = path.isEmpty() ? QString() : path + QLatin1Char('/');
        const Entry *mostImportant = nullptr;
        for (const Entry &entry : m_entries) {
            if (entry.path.startsWith(prefix)
                && (!mostImportant || folderRank(entry, untrackedMarksFolders) > folderRank(*mostImportant, untrackedMarksFolders))) {
                mostImportant = &entry;
            }
        }
        if (mostImportant && folderRank(*mostImportant, untrackedMarksFolders) > 0) {
            return mostImportant->version == KVersionControlPlugin::ConflictingVersion ? KVersionControlPlugin::ConflictingVersion
                                                                                       : KVersionControlPlugin::LocallyModifiedUnstagedVersion;
        }
    }
    return KVersionControlPlugin::NormalVersion;
}

QList<GitStatus::Entry> GitStatus::entries() const
{
    return m_entries.values();
}

QList<GitStatus::Entry> GitStatus::sortedEntries() const
{
    QList<Entry> entries = m_entries.values();
    std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        return a.path < b.path;
    });
    return entries;
}

GitStatus::Branch GitStatus::branch() const
{
    return m_branch;
}

bool GitStatus::isEmpty() const
{
    return m_entries.isEmpty();
}
