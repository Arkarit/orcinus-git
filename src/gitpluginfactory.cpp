/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitplugin.h"
#include "gitwindowplugin.h"

#include <KPluginFactory>

// One module for both: Orcinus asks it for the window plugin and for the version control plugin.
K_PLUGIN_FACTORY_WITH_JSON(GitPluginFactory, "orcinus_git.json", registerPlugin<GitPlugin>(); registerPlugin<GitWindowPlugin>();)

#include "gitpluginfactory.moc"
