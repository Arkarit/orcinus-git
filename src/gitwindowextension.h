/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITWINDOWEXTENSION_H
#define ORCINUSGIT_GITWINDOWEXTENSION_H

#include "gitjob.h"

#include <Orcinus/WindowExtension>

#include <QPointer>

class BranchMenu;
class StashMenu;
class GitPanel;

/**
 * Git in one main window, for the working tree that the active view shows: the Git menu and the
 * workbench panel.
 */
class GitWindowExtension : public Orcinus::WindowExtension
{
    Q_OBJECT

public:
    explicit GitWindowExtension(Orcinus::WindowContext *context);
    ~GitWindowExtension() override;

    QList<Orcinus::PanelInfo> panels() const override;
    Orcinus::Panel *createPanel(const QString &id) override;
    Orcinus::SettingsPage *createPanelSettingsPage(const QString &id, QWidget *parent) override;
    QList<QAction *> actions() const override;
    QString menuTitle() const override;
    QList<Orcinus::AiToolInfo> aiTools() const override;
    void callAiTool(Orcinus::AiToolCall *call) override;

    /// Shows a file of the working tree @p shownRoot in the active view and selects it. Of a
    /// deleted one, the nearest folder that still exists.
    static void showInView(Orcinus::WindowContext *context, const QString &shownRoot, const QString &path);
    /**
     * "Git Commit…" in the main window @p window: in its panel if that is visible and shows this
     * working tree, otherwise in the commit window.
     */
    static void startCommit(const QString &root, QWidget *window, const QStringList &paths = {});
    /// @return The context of the main window @p window, or null.
    static Orcinus::WindowContext *contextOf(const QWidget *window);

private:
    QAction *createAction(const QString &id, const QString &icon, const QString &text, const QString &toolTip, GitJob::Operation operation);
    void updateRepository();
    void updateActions();
    void run(GitJob::Operation operation);

    QString m_root; ///< the working tree of the active view, empty outside of one
    QString m_shownRoot; ///< the same folder as the view shows it, maybe through a link
    QList<QAction *> m_actions; ///< without separators
    QAction *m_separator = nullptr;
    QAction *m_overviewAction = nullptr;
    QAction *m_branchAction = nullptr;
    std::unique_ptr<BranchMenu> m_branchMenu;
    QAction *m_stashAction = nullptr;
    QAction *m_logAction = nullptr;
    std::unique_ptr<StashMenu> m_stashMenu;
    QPointer<GitPanel> m_panel;
};

#endif
