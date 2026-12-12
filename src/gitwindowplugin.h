/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITWINDOWPLUGIN_H
#define ORCINUSGIT_GITWINDOWPLUGIN_H

#include <Orcinus/WindowPlugin>

/**
 * Git in Orcinus' main windows: the Git menu and the workbench panel will live in the extension
 * this plugin creates for each window. It does not add anything visible yet.
 */
class GitWindowPlugin : public Orcinus::WindowPlugin
{
    Q_OBJECT

public:
    explicit GitWindowPlugin(QObject *parent = nullptr);
    ~GitWindowPlugin() override;

    Orcinus::WindowExtension *createExtension(Orcinus::WindowContext *context) override;
};

#endif
