/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitwindowplugin.h"

#include "gitsettingspages.h"
#include "gitwindowextension.h"

#include <KLocalizedString>

GitWindowPlugin::GitWindowPlugin(QObject *parent)
    : Orcinus::WindowPlugin(parent)
{
}

GitWindowPlugin::~GitWindowPlugin() = default;

Orcinus::WindowExtension *GitWindowPlugin::createExtension(Orcinus::WindowContext *context)
{
    return new GitWindowExtension(context);
}

bool GitWindowPlugin::hasSettings() const
{
    return true;
}

QList<Orcinus::SettingsPage *> GitWindowPlugin::createSettingsPages(QWidget *parent)
{
    auto *general = new GitSettingsPage(GitSettingsPage::General, parent);
    general->setTitle(i18nc("@title:tab settings", "General"));
    auto *commit = new GitSettingsPage(GitSettingsPage::Commit, parent);
    commit->setTitle(i18nc("@title:tab settings", "Commit"));
    auto *lfs = new GitSettingsPage(GitSettingsPage::Lfs, parent);
    lfs->setTitle(i18nc("@title:tab settings", "Git LFS"));
    return {general, commit, lfs};
}

#include "moc_gitwindowplugin.cpp"
