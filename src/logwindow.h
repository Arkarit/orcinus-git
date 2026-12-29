/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_LOGWINDOW_H
#define ORCINUSGIT_LOGWINDOW_H

#include "gitrepository.h"

#include <QDialog>
#include <QFutureWatcher>
#include <QPointer>
#include <QTimer>

class CommitDiffView;
class QCheckBox;
class QLabel;
class QMenu;
class QLineEdit;
class QPlainTextEdit;
class QTreeWidget;
class QTreeWidgetItem;

/**
 * The window "Log": the commits of the current branch (or of all), with their labels, the whole
 * message, the changed files of the current one and the changes of the current file. Also for some files or folders. See
 * docs/design/08-log.md.
 *
 * Not modal, one for each working tree and paths. The next commits are read while scrolling; a
 * filter reads all of them and searches messages, authors and hashes.
 */
class LogWindow : public QDialog
{
    Q_OBJECT

public:
    /// @param paths Only the commits that changed these files or folders (relative to the root); all if empty.
    LogWindow(const QString &root, const QStringList &paths = QStringList(), QWidget *mainWindow = nullptr);
    ~LogWindow() override;

    /// Opens the window, or brings the one of these files to the front.
    static LogWindow *open(const QString &root, const QStringList &paths, QWidget *mainWindow);

    QTreeWidget *commits() const;
    QTreeWidget *files() const;
    QString message() const;
    QString diffText() const;
    void setFilter(const QString &text);
    void setAllBranches(bool all);
    /// @return Whether commits are being read.
    bool isReading() const;
    /// The menu of the commit of @p item, or of the changed file of @p item.
    void fillCommitMenu(QMenu *menu, QTreeWidgetItem *item);
    void fillFileMenu(QMenu *menu, QTreeWidgetItem *item);

Q_SIGNALS:
    /// Commits were read and shown.
    void commitsShown();
    /// The message and the files of the current commit are shown.
    void detailsShown();

private:
    void reload();
    void readMore();
    void applyFilter();
    void showCommits();
    void showDetails();
    void showDiff();
    void compareCurrentFile();
    void compareWithPrevious(const QString &hash, const GitStatus::Entry &entry);
    void saveAs(const QString &hash, const QString &path);
    const GitRepository::Commit *commitOf(const QTreeWidgetItem *item) const;

    const QString m_root;
    const QStringList m_paths;
    QPointer<QWidget> m_mainWindow;
    QLineEdit *m_filter = nullptr;
    QCheckBox *m_allBranches = nullptr;
    QLabel *m_count = nullptr;
    QTreeWidget *m_commits = nullptr;
    QPlainTextEdit *m_message = nullptr;
    QTreeWidget *m_files = nullptr;
    CommitDiffView *m_diff = nullptr;
    QList<GitRepository::Commit> m_all; ///< read so far, the newest first
    bool m_complete = false; ///< all are read
    QFutureWatcher<QList<GitRepository::Commit>> m_reader;
    bool m_readAgain = false; ///< the query changed while reading
    QFutureWatcher<GitRepository::CommitDetails> m_detailsReader;
    QList<GitStatus::Entry> m_shownFiles;
    QString m_shownHash;
    QTimer m_filterTimer;
    bool m_refreshOnChange = false; ///< an action of this window changes branches or tags
};

#endif
