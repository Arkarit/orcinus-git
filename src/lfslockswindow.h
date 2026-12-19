/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_LFSLOCKSWINDOW_H
#define ORCINUSGIT_LFSLOCKSWINDOW_H

#include <QDialog>

class LfsLocks;
class QLabel;
class QPushButton;
class QTreeWidget;

/// All locks of Git LFS in a repository, not modal.
class LfsLocksWindow : public QDialog
{
    Q_OBJECT

public:
    /// Shows the window for @p root, or brings the one that is open to the front.
    static LfsLocksWindow *open(const QString &root, QWidget *window);

private:
    LfsLocksWindow(const QString &root, QWidget *window);
    void update();
    void updateButtons();
    QStringList selectedIds() const;

    LfsLocks *const m_locks;
    QTreeWidget *m_list;
    QLabel *m_state;
    QPushButton *m_refresh;
    QPushButton *m_unlock;
};

#endif
