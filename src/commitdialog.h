/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_COMMITDIALOG_H
#define ORCINUSGIT_COMMITDIALOG_H

#include "gitrepository.h"

#include <QDialog>
#include <QFutureWatcher>

class GitFileList;
class QCheckBox;
class QDialogButtonBox;
class QLabel;
class QPlainTextEdit;

/**
 * Commits changes of a working tree: the changed files with check boxes, the diff of the current
 * one, and the message.
 *
 * All changes are checked, files that are not added yet are not; checking one adds it. The user does
 * not need to know what "staged" means. If only a part of a file was staged in a terminal, the file
 * is partially checked and just that part is committed. While a merge is in progress, all that is
 * staged belongs to the commit, and checking a file with conflicts marks them as resolved.
 *
 * Commits on accept, in a worker thread; an error keeps the dialog open.
 */
class CommitDialog : public QDialog
{
    Q_OBJECT

public:
    /// @param paths Files and folders (relative to the root) to check; all changes if empty.
    explicit CommitDialog(const QString &root, QWidget *parent = nullptr, const QStringList &paths = QStringList());
    ~CommitDialog() override;

    /// Shows the dialog for @p root and tells the views about the commit.
    static void commitIn(const QString &root, QWidget *parent, const QStringList &paths = QStringList());

    /// The paths that are checked, also partially, relative to the root.
    QStringList checkedPaths() const;
    Qt::CheckState checkState(const QString &path) const;
    void setCheckState(const QString &path, Qt::CheckState state);
    void setMessage(const QString &message);
    QString message() const;
    void setAmend(bool amend);

    /// @return Whether the commit button is enabled.
    bool canCommit() const;
    /// @return Why the commit is not possible or has failed, or an empty string.
    QString problem() const;
    QString diffText() const;

    /// A sentence about what was committed.
    QString summary() const;

    void accept() override;
    void reject() override;

private:
    const GitStatus::Entry *entryOf(const QString &path) const;
    /// Sets the check state a file starts with.
    void setUpFile(const GitStatus::Entry &entry, const QStringList &chosen);
    /// The files to list, as set by the user, and tells about the others.
    QList<GitStatus::Entry> shownEntries(const QList<GitStatus::Entry> &entries);
    void reload();
    void toggleAmend(bool amend);
    void update();
    void updateDiff();
    void updateMessageHint();
    void setBusy(bool busy);
    QString obstacle() const;
    /// @return Whether the chosen state of the file exists only in git's index, not as a file.
    bool isFromIndex(const GitStatus::Entry &entry, Qt::CheckState state) const;
    void committed(const QString &error);

    const GitRepository m_repository;
    QList<GitStatus::Entry> m_entries; ///< all files in the list
    GitRepository::Pending m_pending = GitRepository::Pending::None;
    const QStringList m_chosen; ///< what the dialog was opened for
    QStringList m_hiddenPaths; ///< changed files that are not in the list
    bool m_showAll = false;
    GitFileList *m_files = nullptr;
    QLabel *m_hidden = nullptr; ///< how many files are not shown
    QPlainTextEdit *m_diff = nullptr;
    QPlainTextEdit *m_message = nullptr;
    QLabel *m_messageHint = nullptr;
    QCheckBox *m_amend = nullptr;
    QLabel *m_problem = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
    QString m_error; ///< of the last attempt
    QString m_messageBeforeAmend;
    QString m_summary;
    QFutureWatcher<QString> m_commit;
    QFutureWatcher<QString> m_diffReader;
    bool m_diffOutdated = false;
};

#endif
