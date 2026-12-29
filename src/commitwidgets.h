/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_COMMITWIDGETS_H
#define ORCINUSGIT_COMMITWIDGETS_H

#include "gitfilelist.h"

#include <QFutureWatcher>
#include <QPlainTextEdit>
#include <QPointer>

class CommitDraft;
class KMessageWidget;
class QAction;
class QCheckBox;
class QHBoxLayout;
class QLabel;
class QToolButton;

/// The changed files of a CommitDraft with their check boxes.
class CommitFileList : public GitFileList
{
    Q_OBJECT

public:
    CommitFileList(Form form, const QString &name, QWidget *parent = nullptr);
    ~CommitFileList() override;

    /// Null for none.
    void setDraft(CommitDraft *draft);
    /// Leaves out files for which @p shown returns false. Call showFiles() when its result changes.
    void setShown(const std::function<bool(const GitStatus::Entry &)> &shown);
    void showFiles();
    QLabel *createCheckLinks(QWidget *parent);

Q_SIGNALS:
    void filesShown();

private:
    void check(const QString &kind);

    QPointer<CommitDraft> m_draft;
    std::function<bool(const GitStatus::Entry &)> m_shown;
};

/// The changes of the current file of a CommitDraft, of a list of files, or of a commit. Reads them only while it is visible.
class CommitDiffView : public QPlainTextEdit
{
    Q_OBJECT

public:
    explicit CommitDiffView(QWidget *parent = nullptr);
    ~CommitDiffView() override;

    void setDraft(CommitDraft *draft);
    /// Without a draft: shows all changes of these files since the last commit.
    void setEntries(const QString &root, const QList<GitStatus::Entry> &entries);
    /// Without a draft: shows what the commit @p hash changed in @p path, one of its files @p entries.
    void setCommit(const QString &root, const QString &hash, const QList<GitStatus::Entry> &entries, const QString &path);
    void setPath(const QString &path);
    QString path() const;

protected:
    void showEvent(QShowEvent *event) override;

private:
    void update();

    QPointer<CommitDraft> m_draft;
    QString m_root; ///< of m_entries
    QList<GitStatus::Entry> m_entries;
    QString m_commit; ///< whose changes are shown; empty for those since the last commit
    QString m_path;
    QString m_shownPath; ///< with the commit
    QFutureWatcher<QString> m_reader;
    bool m_outdated = false;
};

/**
 * The message of a CommitDraft and what belongs to it. The commit window and the panel arrange
 * these widgets differently; they belong to the layout they are put into.
 */
class CommitControls : public QObject
{
    Q_OBJECT

public:
    /// @param parent Of the widgets until they are in a layout.
    /// @param stayOffered "Commit and Stay" in the menu of the button.
    CommitControls(QWidget *parent, bool stayOffered);
    ~CommitControls() override;

    void setDraft(CommitDraft *draft);
    /// The window for the questions of "Commit and Push".
    void setMainWindow(QWidget *window);
    QHBoxLayout *messageActions();

    QPlainTextEdit *const message;
    QLabel *const hint; ///< about the form of the message
    QLabel *const length; ///< of the first line
    QCheckBox *const amend;
    QToolButton *const recent;
    /// Prepares a request to Orcinus' AI assistant; only there if the window has one.
    QToolButton *const suggest;
    QToolButton *const commit;
    KMessageWidget *const problem;
    KMessageWidget *const lfs; ///< files that should go to Git LFS, but cannot or do not, or will not be pushed
    QLabel *const news; ///< changes that came while the message was written
    QLabel *const done; ///< what was committed, with a link to push it

Q_SIGNALS:
    /// The user started a commit here.
    void started(bool stay);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void start(bool stay, bool push);
    void update();
    void updateMessage();
    void fillRecentMenu();
    void askForMessage();
    /// Puts Git's @p error into the AI assistant's input field, with a request to explain it.
    void askAboutFailure(const QString &error);

    QPointer<CommitDraft> m_draft;
    QPointer<QWidget> m_mainWindow;
    QAction *m_setUpLfs;
    QAction *m_storeInLfs;
    bool m_pushAfterwards = false;
    bool m_startedHere = false; ///< the running commit was started in this form
};

#endif
