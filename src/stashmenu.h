/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_STASHMENU_H
#define ORCINUSGIT_STASHMENU_H

#include <QMenu>

/**
 * The menu "Stash": stashes changes of a working tree (StashDialog), pops the newest stash, opens
 * the list of all (StashWindow). Reads them each time it is opened. See docs/design/07-branches.md.
 */
class StashMenu : public QMenu
{
    Q_OBJECT

public:
    explicit StashMenu(QWidget *parent = nullptr);
    ~StashMenu() override;

    void setRoot(const QString &root);

    /// Fills the menu; happens by itself when it opens.
    void populate();

private:
    QWidget *dialogParent() const;

    QString m_root;
};

#endif
