/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitstatus.h"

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
    if (workTree == 'D') {
        entry.version = KVersionControlPlugin::MissingVersion;
    } else if (workTree != '.') {
        entry.version = KVersionControlPlugin::LocallyModifiedUnstagedVersion;
    } else if (index == 'A' || index == 'C') {
        entry.version = KVersionControlPlugin::AddedVersion;
    } else if (index == 'D') {
        entry.version = KVersionControlPlugin::RemovedVersion;
    } else {
        entry.version = KVersionControlPlugin::LocallyModifiedVersion;
    }
    return entry;
}

/// Rank of a state for a folder: the higher, the more it matters.
int folderRank(const GitStatus::Entry &entry)
{
    switch (entry.version) {
    case KVersionControlPlugin::ConflictingVersion:
        return 3;
    case KVersionControlPlugin::IgnoredVersion:
        return 0;
    case KVersionControlPlugin::LocallyModifiedVersion:
    case KVersionControlPlugin::AddedVersion:
    case KVersionControlPlugin::RemovedVersion:
        return 1;
    default: // unstaged changes, missing and new files
        return 2;
    }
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
            ++i; // the original path
            break;
        }
        case 'u': { // u XY sub m1 m2 m3 mW h1 h2 h3 path
            const QList<QByteArray> fields = record.split(' ');
            if (fields.size() < 11) {
                continue;
            }
            entry.version = KVersionControlPlugin::ConflictingVersion;
            entry.staged = true;
            path = fields.mid(10).join(' ');
            break;
        }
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

KVersionControlPlugin::ItemVersion GitStatus::versionOf(const QString &path, bool isDir) const
{
    const auto exact = m_entries.constFind(isDir ? path + QLatin1Char('/') : path);
    if (exact != m_entries.constEnd()) {
        return exact->version;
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
            return folder->version;
        }
    }

    if (isDir) {
        const QString prefix = path.isEmpty() ? QString() : path + QLatin1Char('/');
        const Entry *mostImportant = nullptr;
        for (const Entry &entry : m_entries) {
            if (entry.path.startsWith(prefix) && (!mostImportant || folderRank(entry) > folderRank(*mostImportant))) {
                mostImportant = &entry;
            }
        }
        if (mostImportant && folderRank(*mostImportant) > 0) {
            switch (folderRank(*mostImportant)) {
            case 3:
                return KVersionControlPlugin::ConflictingVersion;
            case 2:
                return KVersionControlPlugin::LocallyModifiedUnstagedVersion;
            default:
                return KVersionControlPlugin::LocallyModifiedVersion;
            }
        }
    }
    return KVersionControlPlugin::NormalVersion;
}

QList<GitStatus::Entry> GitStatus::entries() const
{
    return m_entries.values();
}

bool GitStatus::isEmpty() const
{
    return m_entries.isEmpty();
}
