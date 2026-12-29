/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_STASHWINDOW_H
#define ORCINUSGIT_STASHWINDOW_H

#include "gitjob.h"
#include "gitrepository.h"

#include <QDialog>

class CommitDiffView;
class QAction;
class QLabel;
class QMenu;
class QTreeWidget;

/**
 * The window "Stash List": the stashes of a repository, the files of the current one and the changes
 * of the current file. Applies a stash, with or without deleting it, or deletes it. See
 * docs/design/07-branches.md.
 *
 * Not modal, one for each working tree.
 */
class StashWindow : public QDialog
{
    Q_OBJECT

public:
    explicit StashWindow(const QString &root, QWidget *mainWindow = nullptr);
    ~StashWindow() override;

    /// Opens the window, or brings the one of this working tree to the front.
    static StashWindow *open(const QString &root, QWidget *mainWindow);

    /// @return The name of a stash as shown in lists, also if the user gave none.
    static QString shownName(const GitRepository::Stash &stash);

    QTreeWidget *stashes() const;
    QTreeWidget *files() const;
    QString diffText() const;
    void fillMenu(QMenu *menu);

private:
    void read();
    void showFiles();
    void showDiff();
    void updateActions();
    void view();
    void start(GitJob::Operation operation);
    void deleteCurrent();
    /// @return The commit of the current stash, or an empty string.
    QString currentCommit() const;
    QString currentName() const;
    /// @return The current file, or nullptr.
    const GitStatus::Entry *currentFile() const;

    const QString m_root;
    QTreeWidget *m_stashes = nullptr;
    QTreeWidget *m_files = nullptr;
    CommitDiffView *m_diff = nullptr;
    QLabel *m_status = nullptr;
    QAction *m_view = nullptr;
    QAction *m_apply = nullptr;
    QAction *m_applyAndDelete = nullptr;
    QAction *m_delete = nullptr;
    QList<GitStatus::Entry> m_shownFiles;
};

#endif
