/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITSETTINGS_H
#define ORCINUSGIT_GITSETTINGS_H

#include <QObject>

/**
 * The settings of the plugin, for all windows, in "orcinus-gitrc". What git has a setting for is
 * not here but in git, e.g. the diff program.
 *
 * Use it in the GUI thread only.
 */
class GitSettings : public QObject
{
    Q_OBJECT

public:
    /// What a double click on a changed file does.
    enum class DoubleClick {
        Compare, ///< with the last commit, in the diff program
        UnifiedDiff, ///< shows the changes as text
        Open, ///< opens the file
    };

    /// What the file view does when files are selected in the panel, and the other way round.
    enum class LinkFiles {
        No,
        Folder, ///< the view goes to the folder of the file
        Expand, ///< the view expands the folders down to the file
        ExpandAndCollapse, ///< and collapses them again
    };

    static constexpr int DefaultSummaryLength = 72;
    static constexpr int DefaultLargeFileSize = 50;
    static constexpr int DefaultCommitCount = 20;

    static GitSettings *instance();

    DoubleClick doubleClick() const;
    void setDoubleClick(DoubleClick action);

    /// The text window of the plugin is used instead of an external diff program.
    bool ownDiffWindow() const;
    void setOwnDiffWindow(bool own);

    /// Untracked files mark the folders above them as modified (as TortoiseSVN's option); off by default.
    bool untrackedMarksFolders() const;
    void setUntrackedMarksFolders(bool marks);

    /// The commit dialog shows untracked files.
    bool commitShowsNew() const;
    void setCommitShowsNew(bool shown);

    /// From which length of the first line of a message the commit dialog gives a hint.
    int summaryLength() const;
    void setSummaryLength(int length);

    /// From which size on, in MiB, the commit dialog warns about a file that does not go to Git LFS; 0: never.
    int largeFileSize() const;
    void setLargeFileSize(int size);

    // ---- the panel ----
    bool commitsShown() const;
    void setCommitsShown(bool shown);

    int commitCount() const;
    void setCommitCount(int count);

    LinkFiles linkFiles() const;
    void setLinkFiles(LinkFiles link);
    /// Switches between LinkFiles::No and the kind that was used last.
    void setFilesLinked(bool linked);

Q_SIGNALS:
    /// A setting has another value now.
    void changed();

private:
    GitSettings();
    template<typename T>
    void write(const char *group, const char *key, const T &value, const T &current);
};

#endif
