/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_COMMITDIALOG_H
#define ORCINUSGIT_COMMITDIALOG_H

#include <QDialog>
#include <QPointer>

class CommitControls;
class CommitDiffView;
class CommitDraft;
class CommitFileList;
class QCheckBox;
class QLabel;

/**
 * The window "Commit": the CommitDraft of a working tree with the message on top, as in
 * TortoiseGit, and the diff next to the files.
 *
 * Not modal, one for each working tree. It closes after a commit that was started in it; an error
 * keeps it open.
 */
class CommitDialog : public QDialog
{
    Q_OBJECT

public:
    /// @param mainWindow The window of Orcinus it belongs to; may be null.
    /// @param paths Files and folders (relative to the root) to check, see CommitDraft::choose().
    explicit CommitDialog(const QString &root, QWidget *mainWindow = nullptr, const QStringList &paths = QStringList());
    ~CommitDialog() override;

    /// Opens the window, or brings the one of this working tree to the front.
    static CommitDialog *open(const QString &root, QWidget *mainWindow, const QStringList &paths = QStringList());

    CommitDraft *draft() const;
    QString diffText() const;
    /// Makes @p path the current file.
    void setCurrentPath(const QString &path);

    /// Commits.
    void accept() override;
    void reject() override;

private:
    void updateLabels();
    void check(const QString &kind);

    CommitDraft *const m_draft;
    QPointer<QWidget> m_mainWindow;
    CommitControls *m_controls = nullptr;
    CommitFileList *m_files = nullptr;
    CommitDiffView *m_diff = nullptr;
    QLabel *m_branch = nullptr;
    QLabel *m_count = nullptr;
    QLabel *m_hidden = nullptr; ///< how many files are not shown
    QCheckBox *m_showNew = nullptr;
    bool m_showAll = false;
    bool m_closeAfterCommit = false;
};

#endif
