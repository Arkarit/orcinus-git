/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITSETTINGSPAGES_H
#define ORCINUSGIT_GITSETTINGSPAGES_H

#include <Orcinus/SettingsPage>

class QCheckBox;
class QComboBox;
class QSpinBox;

/// The settings of the plugin: what is not only about the panel. Orcinus shows one tab per part.
class GitSettingsPage : public Orcinus::SettingsPage
{
    Q_OBJECT

public:
    enum Part {
        General = 1, ///< diff program, double click
        Commit = 2, ///< the commit dialog
        Lfs = 4, ///< Git LFS
        All = General | Commit | Lfs,
    };
    Q_DECLARE_FLAGS(Parts, Part)

    explicit GitSettingsPage(Parts parts = All, QWidget *parent = nullptr);
    ~GitSettingsPage() override;

    void apply() override;
    void restoreDefaults() override;

private:
    void fillDiffPrograms();

    // Only those of the parts shown; the others are nullptr.
    QComboBox *m_diffProgram = nullptr;
    QComboBox *m_doubleClick = nullptr;
    QCheckBox *m_untrackedMarksFolders = nullptr;
    QCheckBox *m_commitShowsNew = nullptr;
    QSpinBox *m_summaryLength = nullptr;
    QSpinBox *m_largeFileSize = nullptr;
};

Q_DECLARE_OPERATORS_FOR_FLAGS(GitSettingsPage::Parts)

/// The settings of the workbench panel.
class GitPanelSettingsPage : public Orcinus::SettingsPage
{
    Q_OBJECT

public:
    explicit GitPanelSettingsPage(QWidget *parent = nullptr);
    ~GitPanelSettingsPage() override;

    void apply() override;
    void restoreDefaults() override;

private:
    QCheckBox *m_commitsShown;
    QSpinBox *m_commitCount;
    bool m_commitsShownBefore;
    QComboBox *m_linkFiles;
    int m_linkFilesBefore;
};

#endif
