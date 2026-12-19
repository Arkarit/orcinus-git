/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_LFSLOCKS_H
#define ORCINUSGIT_LFSLOCKS_H

#include "gitrepository.h"

#include <QElapsedTimer>
#include <QObject>

class QWidget;

/**
 * The locks of Git LFS for a working tree, as the server reported them last. There is one object for
 * each working tree, for all windows. Everything that asks the server runs in a worker thread.
 */
class LfsLocks : public QObject
{
    Q_OBJECT

public:
    static LfsLocks *of(const QString &root);
    ~LfsLocks() override;

    QString root() const;
    QList<GitRepository::LfsLock> locks() const;
    /// @return The lock of a file, or one without an id.
    GitRepository::LfsLock lockOf(const QString &path) const;
    /// "Locked by Kim since …"; empty without a lock.
    QString description(const QString &path) const;

    bool isBusy() const;
    /// Why the last query failed; then locks() may be outdated.
    QString error() const;
    /// Whether the server has answered since the program was started.
    bool isKnown() const;

    /// Asks the server. Never asks the user for a password.
    void refresh();
    /// Likewise, but only if the last answer is older than some minutes, or after a fetch, pull or push.
    void refreshIfOld();

    void lock(const QStringList &paths, QWidget *window);
    /// Asks before it removes the locks of others, or unlocks a file that has changes.
    void unlock(const QList<GitRepository::LfsLock> &locks, QWidget *window);

Q_SIGNALS:
    void changed();

private:
    explicit LfsLocks(const QString &root);
    void run(const std::function<QString(const GitRepository &)> &operation, const std::function<void(const QString &)> &finished);
    void apply(const GitRepository::LfsLockList &list);

    const QString m_root;
    GitRepository::LfsLockList m_list;
    QHash<QString, qsizetype> m_positions; ///< in the list
    int m_running = 0;
    bool m_refreshing = false;
    bool m_known = false;
    QElapsedTimer m_age; ///< since the last query
};

#endif
