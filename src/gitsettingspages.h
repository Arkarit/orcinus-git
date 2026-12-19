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

/// The settings of the plugin: what is not only about the panel.
class GitSettingsPage : public Orcinus::SettingsPage
{
    Q_OBJECT

public:
    explicit GitSettingsPage(QWidget *parent = nullptr);
    ~GitSettingsPage() override;

    void apply() override;
    void restoreDefaults() override;

private:
    void fillDiffPrograms();

    QComboBox *m_diffProgram;
    QComboBox *m_doubleClick;
    QComboBox *m_commitFiles;
    QCheckBox *m_commitShowsNew;
    QSpinBox *m_summaryLength;
    QSpinBox *m_largeFileSize;
};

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
};

#endif
