/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitplugin.h"

#include <KPluginFactory>

K_PLUGIN_CLASS_WITH_JSON(GitPlugin, "orcinus_git.json")

#include "gitpluginfactory.moc"
