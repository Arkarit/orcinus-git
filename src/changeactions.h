/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_CHANGEACTIONS_H
#define ORCINUSGIT_CHANGEACTIONS_H

#include <Dolphin/KVersionControlPlugin>

#include <QObject>
#include <QStringList>

class QAction;

/**
 * The actions for files that git knows, for the context menus of the view and of the panel:
 * revert their changes, take an add back, or stop versioning them. See docs/design/05-file-actions.md.
 */
class ChangeActions : public QObject
{
    Q_OBJECT

public:
    struct Item {
        QString path; ///< relative to the root; a folder ends with '/'
        KVersionControlPlugin::ItemVersion version; ///< of a folder the most important change below it
    };

    explicit ChangeActions(QObject *parent = nullptr);
    ~ChangeActions() override;

    /**
     * @param root The working tree.
     * @param items The chosen items, without those git does not know or ignores.
     * @return The actions that make sense for all of them, owned by this object and valid for these
     *         items until the next call.
     */
    QList<QAction *> actionsFor(const QString &root, const QList<Item> &items);

private:
    void undoAdd();
    void stopVersioning();

    QString m_root;
    QStringList m_paths;
    QAction *m_revert = nullptr;
    QAction *m_undoAdd = nullptr;
    QAction *m_stopVersioning = nullptr;
};

#endif
