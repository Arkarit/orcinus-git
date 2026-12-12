/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_BRANCHMENU_H
#define ORCINUSGIT_BRANCHMENU_H

#include <QMenu>

/**
 * Switches, creates and deletes the branches of a working tree. Reads the branches each time it
 * is opened. Git itself refuses to switch when local changes would be lost.
 */
class BranchMenu : public QMenu
{
    Q_OBJECT

public:
    explicit BranchMenu(QWidget *parent = nullptr);
    ~BranchMenu() override;

    void setRoot(const QString &root);

    /// Fills the menu; happens by itself when it opens.
    void populate();

private:
    void switchTo(const QStringList &arguments);
    void createBranch();
    void deleteBranch(const QString &name);

    QString m_root;
};

#endif
