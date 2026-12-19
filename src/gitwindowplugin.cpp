/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitwindowplugin.h"

#include "gitsettingspages.h"
#include "gitwindowextension.h"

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

Orcinus::SettingsPage *GitWindowPlugin::createSettingsPage(QWidget *parent)
{
    return new GitSettingsPage(parent);
}

#include "moc_gitwindowplugin.cpp"
