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

#include <functional>

class QAction;

/**
 * The actions for files that git knows, for the context menus of the view and of the panel:
 * revert or stash their changes, take an add back, or stop versioning them (docs/design/05-file-actions.md);
 * resolve conflicts (docs/design/07-branches.md).
 */
class ChangeActions : public QObject
{
    Q_OBJECT

public:
    struct Item {
        QString path; ///< relative to the root; a folder ends with '/', the root itself is "/"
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
    void editConflicts();
    void resolve(const QString &title, const std::function<QString()> &resolution);

    QString m_root;
    QStringList m_paths;
    QAction *m_revert = nullptr;
    QAction *m_stash = nullptr;
    QAction *m_undoAdd = nullptr;
    QAction *m_stopVersioning = nullptr;
    QAction *m_editConflicts = nullptr;
    QAction *m_useMine = nullptr;
    QAction *m_useTheirs = nullptr;
    QAction *m_markResolved = nullptr;
};

#endif
