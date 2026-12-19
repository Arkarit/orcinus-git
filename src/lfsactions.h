/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_LFSACTIONS_H
#define ORCINUSGIT_LFSACTIONS_H

#include <QObject>
#include <QStringList>

#include <memory>

class QAction;
class QMenu;
class QWidget;

/**
 * The actions for Git LFS in the context menus of the view and of the file lists. There are none
 * for files that have nothing to do with Git LFS.
 */
class LfsActions : public QObject
{
    Q_OBJECT

public:
    explicit LfsActions(QObject *parent = nullptr);
    ~LfsActions() override;

    /**
     * @param root The working tree.
     * @param newFiles The files not added yet, relative to the root; folders end with '/'.
     * @param versionedFiles The other ones, without folders.
     * @return The actions that make sense for them, owned by this object and valid for these
     *         files until the next call.
     */
    QList<QAction *> actionsFor(const QString &root, const QStringList &newFiles, const QStringList &versionedFiles);

private:
    void storeType();
    QAction *locksMenu(const QStringList &files);

    QString m_root;
    QString m_path; ///< one of the files of the type to store
    QAction *m_storeType;
    QStringList m_files; ///< for the menu of the locks
    std::unique_ptr<QMenu> m_menu;
    QAction *m_lock;
    QAction *m_unlock;
};

#endif
