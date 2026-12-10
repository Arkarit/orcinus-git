/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_COMMITDIALOG_H
#define ORCINUSGIT_COMMITDIALOG_H

#include <QDialog>
#include <QStringList>

class QDialogButtonBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;

/**
 * Commits changes of a working tree: the changed files with check boxes (new files unchecked,
 * all others checked), and the message. Commits on accept; an error keeps the dialog open.
 */
class CommitDialog : public QDialog
{
    Q_OBJECT

public:
    CommitDialog(const QString &root, QWidget *parent = nullptr);

    /// The paths that are checked, relative to the root.
    QStringList checkedPaths() const;
    void setMessage(const QString &message);
    void setChecked(const QString &path, bool checked);

    /// A short description of what was committed, e.g. "3 files".
    QString committedSummary() const;

    void accept() override;

private:
    void updateCommitButton();

    QString m_root;
    QListWidget *m_files = nullptr;
    QPlainTextEdit *m_message = nullptr;
    QLabel *m_error = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
    int m_committedCount = 0;
};

#endif
