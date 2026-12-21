/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITWINDOWPLUGIN_H
#define ORCINUSGIT_GITWINDOWPLUGIN_H

#include <Orcinus/WindowPlugin>

/**
 * Git in Orcinus' main windows: creates the extension with the Git menu for each window.
 */
class GitWindowPlugin : public Orcinus::WindowPlugin
{
    Q_OBJECT

public:
    explicit GitWindowPlugin(QObject *parent = nullptr);
    ~GitWindowPlugin() override;

    Orcinus::WindowExtension *createExtension(Orcinus::WindowContext *context) override;
    bool hasSettings() const override;
    QList<Orcinus::SettingsPage *> createSettingsPages(QWidget *parent) override;
};

#endif
