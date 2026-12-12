/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitwindowplugin.h"

#include <Orcinus/WindowExtension>

GitWindowPlugin::GitWindowPlugin(QObject *parent)
    : Orcinus::WindowPlugin(parent)
{
}

GitWindowPlugin::~GitWindowPlugin() = default;

Orcinus::WindowExtension *GitWindowPlugin::createExtension(Orcinus::WindowContext *context)
{
    return new Orcinus::WindowExtension(context);
}

#include "moc_gitwindowplugin.cpp"
