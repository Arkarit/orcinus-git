/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITPLUGIN_H
#define ORCINUSGIT_GITPLUGIN_H

#include "gitstatus.h"

#include <Dolphin/KVersionControlPlugin>

#include <atomic>
#include <memory>

#include <QHash>
#include <QMutex>
#include <QPointer>

class ChangeActions;
class StashMenu;
class LfsActions;
class NewFileActions;
class QAction;
class QMenu;

/**
 * Git for Orcinus: the state of each item as an overlay, and the actions of the context menu.
 *
 * Orcinus calls fileName(), localRepositoryRoot(), beginRetrieval(), itemVersion() and
 * endRetrieval() from a worker thread, the action methods from the GUI thread.
 */
class GitPlugin : public KVersionControlPlugin
{
    Q_OBJECT

public:
    explicit GitPlugin(QObject *parent = nullptr);
    ~GitPlugin() override;

    QString fileName() const override;
    QString localRepositoryRoot(const QString &directory) const override;
    bool beginRetrieval(const QString &directory) override;
    void endRetrieval() override;
    ItemVersion itemVersion(const KFileItem &item) const override;
    QList<QAction *> versionControlActions(const KFileItemList &items) const override;
    QList<QAction *> outOfVersionControlActions(const KFileItemList &items) const override;

private:
    void commit();
    void checkForModifications();
    /// @return The path relative to the root, empty for the root itself; null if it is elsewhere.
    QString relativePath(const KFileItem &item) const;
    /// @return The status of the folder that @p item is in, as read last.
    const GitStatus &statusOf(const KFileItem &item) const;
    void repositoryChanged(const QString &root, const QString &message);

    mutable QMutex m_mutex; ///< guards the members below between the worker and the GUI thread
    QString m_root; ///< as git reports it, without symbolic links
    QString m_shownRoot; ///< the same folder in the paths of the items, maybe through a link
    GitStatus m_status; ///< of the folder that is being read
    /// The status of each folder read, by its path as the view shows it: the view reads every expanded folder
    /// on its own, and the context menu may be opened for an item in any of them.
    QHash<QString, GitStatus> m_statusOf;
    mutable QStringList m_chosen; ///< what the context menu was opened for, relative to the root
    QPointer<QAction> m_commitAction;
    QPointer<QAction> m_overviewAction;
    QPointer<QAction> m_logAction;
    NewFileActions *m_newFileActions = nullptr;
    LfsActions *m_lfsActions = nullptr;
    ChangeActions *m_changeActions = nullptr;
    std::unique_ptr<StashMenu> m_stashMenu; ///< only for the root
    std::unique_ptr<QMenu> m_gitMenu; ///< everything but "Git Commit…"
    std::atomic<bool> m_untrackedMarksFolders = false; ///< the setting, read in the GUI thread
};

#endif
