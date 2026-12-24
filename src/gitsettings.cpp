/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitsettings.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <algorithm>

namespace
{
KConfigGroup config(const char *group)
{
    return KSharedConfig::openConfig(QStringLiteral("orcinus-gitrc"), KConfig::NoGlobals)->group(QLatin1String(group));
}
}

GitSettings::GitSettings() = default;

GitSettings *GitSettings::instance()
{
    static GitSettings settings;
    return &settings;
}

template<typename T>
void GitSettings::write(const char *group, const char *key, const T &value, const T &current)
{
    if (value == current) {
        return;
    }
    KConfigGroup target = config(group);
    target.writeEntry(key, value);
    target.sync();
    Q_EMIT changed();
}

GitSettings::DoubleClick GitSettings::doubleClick() const
{
    const QString value = config("General").readEntry("DoubleClick", QString());
    return value == QLatin1String("UnifiedDiff") ? DoubleClick::UnifiedDiff : value == QLatin1String("Open") ? DoubleClick::Open : DoubleClick::Compare;
}

void GitSettings::setDoubleClick(DoubleClick action)
{
    const auto name = [](DoubleClick value) {
        return value == DoubleClick::UnifiedDiff ? QStringLiteral("UnifiedDiff")
            : value == DoubleClick::Open         ? QStringLiteral("Open")
                                                 : QStringLiteral("Compare");
    };
    write("General", "DoubleClick", name(action), name(doubleClick()));
}

bool GitSettings::ownDiffWindow() const
{
    return config("General").readEntry("OwnDiffWindow", false);
}

void GitSettings::setOwnDiffWindow(bool own)
{
    write("General", "OwnDiffWindow", own, ownDiffWindow());
}

bool GitSettings::untrackedMarksFolders() const
{
    return config("General").readEntry("UntrackedMarksFolders", false);
}

void GitSettings::setUntrackedMarksFolders(bool marks)
{
    write("General", "UntrackedMarksFolders", marks, untrackedMarksFolders());
}

bool GitSettings::commitShowsNew() const
{
    return config("Commit").readEntry("ShowNotVersioned", true);
}

void GitSettings::setCommitShowsNew(bool shown)
{
    write("Commit", "ShowNotVersioned", shown, commitShowsNew());
}

int GitSettings::summaryLength() const
{
    return std::clamp(config("Commit").readEntry("SummaryLength", DefaultSummaryLength), 20, 500);
}

void GitSettings::setSummaryLength(int length)
{
    write("Commit", "SummaryLength", length, summaryLength());
}

int GitSettings::largeFileSize() const
{
    return std::clamp(config("Commit").readEntry("LargeFileSize", DefaultLargeFileSize), 0, 10000);
}

void GitSettings::setLargeFileSize(int size)
{
    write("Commit", "LargeFileSize", size, largeFileSize());
}

bool GitSettings::commitsShown() const
{
    return config("Panel").readEntry("ShowCommits", false);
}

void GitSettings::setCommitsShown(bool shown)
{
    write("Panel", "ShowCommits", shown, commitsShown());
}

int GitSettings::commitCount() const
{
    return std::clamp(config("Panel").readEntry("CommitCount", DefaultCommitCount), 1, 500);
}

void GitSettings::setCommitCount(int count)
{
    write("Panel", "CommitCount", count, commitCount());
}

namespace
{
const QStringList &linkNames()
{
    static const QStringList names{QStringLiteral("No"), QStringLiteral("Folder"), QStringLiteral("Expand"), QStringLiteral("ExpandAndCollapse")};
    return names;
}

GitSettings::LinkFiles readLink(const char *key)
{
    const qsizetype index = linkNames().indexOf(config("Panel").readEntry(key, QString()));
    return index < 0 ? GitSettings::LinkFiles::Expand : GitSettings::LinkFiles(index);
}
}

GitSettings::LinkFiles GitSettings::linkFiles() const
{
    return readLink("LinkFiles");
}

void GitSettings::setLinkFiles(LinkFiles link)
{
    if (link != LinkFiles::No) {
        config("Panel").writeEntry("LastLinkFiles", linkNames().at(int(link)));
    }
    write("Panel", "LinkFiles", linkNames().at(int(link)), linkNames().at(int(linkFiles())));
}

void GitSettings::setFilesLinked(bool linked)
{
    if (linked != (linkFiles() != LinkFiles::No)) {
        setLinkFiles(linked ? readLink("LastLinkFiles") : LinkFiles::No);
    }
}

#include "moc_gitsettings.cpp"
