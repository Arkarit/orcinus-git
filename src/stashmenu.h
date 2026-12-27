/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_STASHMENU_H
#define ORCINUSGIT_STASHMENU_H

#include <QMenu>

class GitJob;

/**
 * The menu "Put Aside" ("git stash"): puts the changes of a working tree aside, brings changes put
 * aside back, deletes them. Reads them each time it is opened. See docs/design/07-branches.md.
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

    /**
     * Asks for a name, then puts the changes aside.
     * @return The job, or nullptr if the user canceled or a job is running.
     */
    static GitJob *putAside(const QString &root, QWidget *window);

private:
    void deleteStash(const QString &commit, const QString &name);

    QString m_root;
};

#endif
