/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_WORKINGTREEWINDOW_H
#define ORCINUSGIT_WORKINGTREEWINDOW_H

#include "repositorymonitor.h"

#include <QDialog>
#include <QPointer>

class GitFileList;
class QCheckBox;
class QLabel;
class QPushButton;

namespace Orcinus
{
class WindowContext;
}

/**
 * The changes of a working tree in a window of its own, like "Check for Modifications" of
 * TortoiseGit. Not modal; it follows the repository while it is open.
 */
class WorkingTreeWindow : public QDialog
{
    Q_OBJECT

public:
    /**
     * @param root The working tree as git reports it.
     * @param folders Shows only what is below these folders or files (relative to the root), until
     *        the user wants the whole project. Empty: the whole project.
     * @param context The main window to show files in, may be null. The window closes with it.
     */
    WorkingTreeWindow(const QString &root, const QStringList &folders, Orcinus::WindowContext *context);
    ~WorkingTreeWindow() override;

    /// Opens a window, or brings the one to the front that is open for @p root.
    static WorkingTreeWindow *open(const QString &root, const QStringList &folders, Orcinus::WindowContext *context);

Q_SIGNALS:
    /// The window shows the current state of the repository.
    void updated();

private:
    void setFolders(const QStringList &folders);
    void showData(const RepositoryMonitor::Data &data);
    void showFiles();
    void updateSummary();
    bool isInFolders(const QString &path) const;

    const QString m_root;
    QStringList m_folders;
    QPointer<Orcinus::WindowContext> m_context;
    RepositoryMonitor m_monitor;
    QList<GitStatus::Entry> m_entries;
    QLabel *m_branch = nullptr;
    GitFileList *m_files = nullptr;
    QCheckBox *m_showNew = nullptr;
    QCheckBox *m_showIgnored = nullptr;
    QCheckBox *m_wholeProject = nullptr;
    QLabel *m_summary = nullptr;
    QPushButton *m_commit = nullptr;
};

#endif
