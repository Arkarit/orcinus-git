/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_NEWFILEACTIONS_H
#define ORCINUSGIT_NEWFILEACTIONS_H

#include <QObject>
#include <QStringList>

class QAction;

/**
 * The actions for files that git does not know yet, for the context menus of the view and of the
 * panel: add them, or ignore them.
 */
class NewFileActions : public QObject
{
    Q_OBJECT

public:
    explicit NewFileActions(QObject *parent = nullptr);
    ~NewFileActions() override;

    /**
     * @param root The working tree.
     * @param paths The files not added yet, relative to the root; folders end with '/'.
     * @return The actions that make sense for them, owned by this object and valid for these
     *         files until the next call. None without files.
     */
    QList<QAction *> actionsFor(const QString &root, const QStringList &paths);

private:
    void add();
    void addFiles(const QString &root, const QStringList &paths, QWidget *parentWindow);
    void ignore(const QStringList &patterns);

    QString m_root;
    QStringList m_paths;
    QString m_typePattern; ///< e.g. "*.log"
    QAction *m_add = nullptr;
    QAction *m_ignore = nullptr;
    QAction *m_ignoreType = nullptr;
    QAction *m_ignoreFolder = nullptr;
    QString m_folder; ///< with only new files
};

#endif
