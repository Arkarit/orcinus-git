/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_REVERTDIALOG_H
#define ORCINUSGIT_REVERTDIALOG_H

#include "gitstatus.h"

#include <QDialog>
#include <QPointer>

class CommitDiffView;
class GitFileList;
class QCheckBox;
class QLabel;
class QPushButton;

/**
 * The window "Revert": the changed files with check boxes and the diff of the current one. The
 * checked files get the state of the last commit back; what they are now goes to the trash first.
 * See docs/design/05-file-actions.md.
 *
 * Not modal, one for each working tree.
 */
class RevertDialog : public QDialog
{
    Q_OBJECT

public:
    /// @param paths Files and folders (relative to the root) whose changes are listed; all if empty.
    explicit RevertDialog(const QString &root, QWidget *mainWindow = nullptr, const QStringList &paths = QStringList());
    ~RevertDialog() override;

    /// Opens the window, or brings the one of this working tree to the front with these files.
    static RevertDialog *open(const QString &root, QWidget *mainWindow, const QStringList &paths = QStringList());

    /// @return The changes of @p entries that can be reverted: no conflicts, nothing git does not know.
    ///         With @p paths only those at or below them.
    static QList<GitStatus::Entry> revertable(const QList<GitStatus::Entry> &entries, const QStringList &paths);

    GitFileList *files() const;
    QString diffText() const;
    void setDeleteAdded(bool deleteAdded);

    /// Reverts the checked files.
    void accept() override;

Q_SIGNALS:
    /// The revert has ended. @param error Empty on success; then the window closes.
    void finished(const QString &error);

private:
    void read(const QStringList &paths);
    void check(const QString &kind);
    void updateLabels();
    void revert(const QList<GitStatus::Entry> &entries, bool deleteAdded);
    void fail(const QString &error);

    const QString m_root;
    QPointer<QWidget> m_mainWindow;
    QStringList m_paths; ///< whose changes are listed
    QList<GitStatus::Entry> m_entries;
    GitFileList *m_files = nullptr;
    CommitDiffView *m_diff = nullptr;
    QCheckBox *m_deleteAdded = nullptr;
    QLabel *m_count = nullptr;
    QPushButton *m_revert = nullptr;
    bool m_running = false;
};

#endif
