/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITPANEL_H
#define ORCINUSGIT_GITPANEL_H

#include "repositorymonitor.h"

#include <Orcinus/Panel>

#include <QDeadlineTimer>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QUrl>

class BranchMenu;
class CommitControls;
class CommitDiffView;
class CommitDraft;
class CommitFileList;
class CommitList;
class KMessageWidget;
class PanelSection;
class QAction;
class QLabel;
class QSplitter;
class QStackedWidget;
class QToolButton;

namespace Orcinus
{
class WindowContext;
}

/**
 * The workbench: the branch, the CommitDraft and the last commits of the working tree that the
 * active view shows. Diff, Commit and Last Commits can be collapsed. If the panel is wide, the files
 * and the diff are next to the rest. Nothing is read while the panel is hidden.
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
    /// @return The working tree that is shown, or an empty string.
    QString root() const;
    /// "Commit…": checks @p paths (see CommitDraft::choose()) and goes to the message.
    void startCommit(const QStringList &paths);

Q_SIGNALS:
    /// The panel shows the current state of the repository.
    void updated();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void show(const RepositoryMonitor::Data &data);
    void readSettings();
    /// When the user turns to the panel: files may have changed without anybody noticing.
    void readAgain();
    void arrange();
    void updateFiller();
    void updateNotes();
    void updateMissing();
    /// The file view selects the files that are selected in the panel.
    void linkToView();
    /// The panel selects the files that are selected in the file view.
    void linkFromView(const QList<QUrl> &selection);

    Orcinus::WindowContext *const m_context;
    QString m_shownRoot;
    QPointer<CommitDraft> m_draft;
    bool m_active = false;
    QTimer m_linkTimer;
    bool m_linking = false; ///< the selection of the panel comes from the view
    QSet<QUrl> m_viewSelection; ///< the last one that is known
    QSet<QUrl> m_requested; ///< the view was asked to select these and has not done it yet
    QDeadlineTimer m_requestDeadline; ///< until then, other selections of the view are on the way to it
    bool m_wide = false;
    bool m_arranged = false;

    QPointer<QStackedWidget> m_widget;
    QSplitter *m_columns = nullptr;
    QSplitter *m_parts = nullptr; ///< below each other
    QWidget *m_filler = nullptr;
    BranchMenu *m_branchMenu = nullptr;
    QToolButton *m_branch = nullptr;
    QLabel *m_upstream = nullptr;
    KMessageWidget *m_pending = nullptr;
    QAction *m_abortPending = nullptr;
    KMessageWidget *m_done = nullptr; ///< what the last operation did, for a few seconds
    QTimer m_doneTimer;
    QLabel *m_missing = nullptr; ///< files that Git LFS has not downloaded
    QToolButton *m_link = nullptr;
    CommitFileList *m_changes = nullptr;
    PanelSection *m_diffSection = nullptr;
    CommitDiffView *m_diff = nullptr;
    PanelSection *m_commitSection = nullptr;
    CommitControls *m_controls = nullptr;
    PanelSection *m_commitsSection = nullptr;
    QWidget *m_filesPart = nullptr;
    CommitList *m_commits = nullptr;
};

#endif
