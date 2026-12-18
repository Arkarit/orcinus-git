/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITPANEL_H
#define ORCINUSGIT_GITPANEL_H

#include "gitrepository.h"

#include <Orcinus/Panel>

#include <QFutureWatcher>
#include <QPointer>
#include <QTimer>

class BranchMenu;
class KDirWatch;
class NewFileActions;
class QAction;
class QLabel;
class QStackedWidget;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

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

    /// The actions for the chosen files that are not added yet, for the context menu.
    QList<QAction *> newFileActions() const;

Q_SIGNALS:
    /// The panel shows the current state of the repository.
    void updated();

private:
    struct Data {
        QString root;
        GitStatus status;
        QList<GitRepository::Commit> commits;
        GitRepository::Pending pending = GitRepository::Pending::None;
        QString gitDirectory;
        QString commonDirectory;
    };
    static Data read(const QString &root);

    void scheduleUpdate();
    void startUpdate();
    void show(const Data &data);
    void showChanges(const GitStatus &status);
    void showCommits(const QList<GitRepository::Commit> &commits);
    void watch(const Data &data);
    void showInView(const QTreeWidgetItem *item);

    Orcinus::WindowContext *const m_context;
    QString m_root;
    QString m_shownRoot;
    bool m_active = false;
    bool m_updateAgain = false; ///< something changed while the worker was reading
    QTimer m_updateTimer;
    QFutureWatcher<Data> m_reader;
    std::unique_ptr<KDirWatch> m_watch;
    QString m_watched; ///< the root the watch is for

    QPointer<QStackedWidget> m_widget;
    BranchMenu *m_branchMenu = nullptr;
    QToolButton *m_branch = nullptr;
    QLabel *m_upstream = nullptr;
    QLabel *m_pending = nullptr;
    QTreeWidget *m_changes = nullptr;
    NewFileActions *m_newFileActions = nullptr;
    QTreeWidget *m_commits = nullptr;
};

#endif
