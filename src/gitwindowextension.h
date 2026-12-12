/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITWINDOWEXTENSION_H
#define ORCINUSGIT_GITWINDOWEXTENSION_H

#include "gitjob.h"

#include <Orcinus/WindowExtension>

/**
 * The Git menu of one main window: Fetch, Pull and Push for the working tree that the active
 * view shows.
 */
class GitWindowExtension : public Orcinus::WindowExtension
{
    Q_OBJECT

public:
    explicit GitWindowExtension(Orcinus::WindowContext *context);
    ~GitWindowExtension() override;

    QList<QAction *> actions() const override;
    QString menuTitle() const override;

private:
    QAction *createAction(const QString &id, const QString &icon, const QString &text, const QString &toolTip, GitJob::Operation operation);
    void updateRepository();
    void updateActions();
    void run(GitJob::Operation operation);

    QString m_root; ///< the working tree of the active view, empty outside of one
    QList<QAction *> m_actions;
};

#endif
