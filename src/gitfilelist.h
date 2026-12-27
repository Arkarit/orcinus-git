/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITFILELIST_H
#define ORCINUSGIT_GITFILELIST_H

#include "gitfilemodel.h"

#include <QFutureWatcher>
#include <QPointer>
#include <QTimer>
#include <QTreeView>

class ChangeActions;
class LfsActions;
class LfsLocks;
class NewFileActions;
class QMenu;
class QSortFilterProxyModel;

/**
 * The list of changed files, wherever one is shown: in the panel, in the commit dialog, … It has
 * the same look and the same context menu everywhere. See docs/design/01-file-list.md.
 */
class GitFileList : public QTreeView
{
    Q_OBJECT

public:
    enum class Form {
        Compact, ///< for a narrow panel: the name, the folder dimmed behind it, the state
        Full, ///< with columns the user can choose
    };
    /// @param name The user's choice of columns is kept under this name.
    GitFileList(Form form, const QString &name, QWidget *parent = nullptr);
    ~GitFileList() override;

    /// Files get check boxes. Set it before the first files.
    void setCheckable(bool checkable);
    /// For @p column if the user has not chosen the columns.
    void setColumnShownByDefault(GitFileModel::Column column, bool shown);

    /**
     * Shows files and keeps the selection, the scroll position and the collapsed groups.
     * @param root The working tree as git reports it.
     */
    void setFiles(const QString &root, const QList<GitStatus::Entry> &files);
    /// Shows only the files whose path contains @p text.
    void setFilter(const QString &text);
    /// The lines are counted also when no column shows them.
    void setLinesCounted(bool counted);
    GitRepository::LineCount totalLines() const;
    /// Shows nothing, e.g. until the files are read.
    void clear();

    GitFileModel *files() const;
    /// The paths of the selected files in the order of the list, relative to the root.
    QStringList selectedPaths() const;
    void setSelectedPaths(const QStringList &paths);
    /// @return The path of the current file, or an empty string.
    QString currentPath() const;
    void setCurrentPath(const QString &path);

    /// Fills @p menu for the selected files; empty without any.
    void fillContextMenu(QMenu *menu);

    /// The entry "Commit…" in the menu.
    void setCommitOffered(bool offered);
    /// The entry "Go to Folder" in the menu: the view opens the folder and selects the file.
    void setShowInViewOffered(bool offered);

    /// Shows the changes of a file in an external program, or of a new file the file itself.
    void compareWithBase(const QString &path);
    /// Does what the user set for a double click.
    void activateFile(const QString &path);

Q_SIGNALS:
    void currentPathChanged();
    /// The user or setSelectedPaths() selected other files; not when setFiles() removes some.
    void selectedPathsChanged();
    /// The changed lines were counted, some time after setFiles().
    void lineCountsChanged();
    void commitRequested(const QStringList &paths);
    void showInViewRequested(const QString &path);

protected:
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void currentChanged(const QModelIndex &current, const QModelIndex &previous) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QString pathOf(const QModelIndex &proxyIndex) const;
    QModelIndex proxyIndexOf(const QString &path) const;
    QString fullPath(const QString &path) const;
    void setUpHeader();
    /// Groups that are new to the view, also after filtering, are not expanded by themselves.
    void setUpGroups();
    void showHeaderMenu(const QPoint &position);
    void saveHeader() const;
    void readLineCounts();
    void showLocks();
    /// Sets the selected files to the next state of @p reference, or of the current file.
    void toggleSelected(const QString &reference = QString());
    /// @return The file whose check box is at @p position.
    QString checkBoxAt(const QPoint &position) const;
    /// @return The file whose check box @p event is on, if the click is for all selected files.
    QString groupCheckBoxAt(const QMouseEvent *event) const;
    void open(const QString &path, bool choose);

    const Form m_form;
    const QString m_name;
    GitFileModel *m_model = nullptr;
    QSortFilterProxyModel *m_proxy = nullptr;
    LfsActions *m_lfsActions;
    QPointer<LfsLocks> m_locks;
    NewFileActions *m_newFileActions = nullptr;
    ChangeActions *m_changeActions = nullptr;
    QString m_root;
    QSet<int> m_collapsed; ///< groups the user closed
    bool m_linesCounted = false;
    bool m_filled = false;
    bool m_commitOffered = false;
    bool m_showInViewOffered = false;
    bool m_updating = false; ///< while files are replaced
    QString m_groupCheck; ///< the file whose check box was pressed for all selected files
    int m_restoredColumns = 0; ///< the columns whose state the user has saved
    QTimer m_saveTimer; ///< saves the header once the user has stopped resizing a column
    QFutureWatcher<QHash<QString, GitRepository::LineCount>> m_lineReader;
    bool m_linesOutdated = false;
};

#endif
