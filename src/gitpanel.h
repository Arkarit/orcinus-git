/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITPANEL_H
#define ORCINUSGIT_GITPANEL_H

#include "repositorymonitor.h"

#include <Orcinus/Panel>

#include <QFutureWatcher>
#include <QPointer>
#include <QTimer>

class BranchMenu;
class KDirWatch;
class CommitList;
class GitFileList;
class QAction;
class QLabel;
class QStackedWidget;
class QToolButton;

namespace Orcinus
{
class WindowContext;
}

/**
 * The workbench: branch, changed files and last commits of the working tree that the active view
 * shows. Reads them in a worker thread, and only while the panel is visible.
 */
class GitPanel : public Orcinus::Panel
{
    Q_OBJECT

public:
    /// @param actions Are shown in the panel's toolbar.
    GitPanel(Orcinus::WindowContext *context, const QList<QAction *> &actions);
    ~GitPanel() override;

    QWidget *widget() override;
    void activate() override;
    void deactivate() override;

    /**
     * @param root The working tree as git reports it, or an empty string.
     * @param shownRoot The same folder as the view shows it, maybe through a symbolic link.
     */
    void setRepository(const QString &root, const QString &shownRoot);

Q_SIGNALS:
    /// The panel shows the current state of the repository.
    void updated();

private:
    void show(const RepositoryMonitor::Data &data);
    void readSettings();

    Orcinus::WindowContext *const m_context;
    QString m_shownRoot;
    int m_commitCount = 0;
    RepositoryMonitor m_monitor;

    QPointer<QStackedWidget> m_widget;
    BranchMenu *m_branchMenu = nullptr;
    QToolButton *m_branch = nullptr;
    QLabel *m_upstream = nullptr;
    QLabel *m_pending = nullptr;
    GitFileList *m_changes = nullptr;
    QLabel *m_lines = nullptr;
    QToolButton *m_commitsToggle = nullptr;
    CommitList *m_commits = nullptr;
};

#endif
