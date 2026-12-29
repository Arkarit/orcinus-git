/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_STASHDIALOG_H
#define ORCINUSGIT_STASHDIALOG_H

#include "gitstatus.h"

#include <QDialog>
#include <QPointer>

class CommitDiffView;
class GitFileList;
class QLabel;
class QLineEdit;
class QPushButton;

/**
 * The window "Stash Changes": all changes with check boxes, the diff of the current one, and a name.
 * The checked files go to a new stash ("git stash"). See docs/design/07-branches.md.
 *
 * Not modal, one for each working tree.
 */
class StashDialog : public QDialog
{
    Q_OBJECT

public:
    /// @param paths Files and folders (relative to the root) whose changes are checked; those of all
    ///        versioned files if empty.
    explicit StashDialog(const QString &root, QWidget *mainWindow = nullptr, const QStringList &paths = QStringList());
    ~StashDialog() override;

    /// Opens the window, or brings the one of this working tree to the front with these files checked.
    static StashDialog *open(const QString &root, QWidget *mainWindow, const QStringList &paths = QStringList());

    GitFileList *files() const;
    QStringList checkedPaths() const;
    void setName(const QString &name);

    /// Stashes the checked files.
    void accept() override;

Q_SIGNALS:
    /// @param error Empty on success; then the window closes.
    void finished(const QString &error);

private:
    void read();
    void checkPaths(const QStringList &paths);
    void check(const QString &kind);
    void updateLabels();
    void fail(const QString &error);
    QList<GitStatus::Entry> checkedEntries() const;

    const QString m_root;
    QList<GitStatus::Entry> m_entries;
    QLineEdit *m_name = nullptr;
    GitFileList *m_files = nullptr;
    CommitDiffView *m_diff = nullptr;
    QLabel *m_count = nullptr;
    QPushButton *m_stash = nullptr;
    bool m_running = false;
};

#endif
