/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "lfslocks.h"

#include "gitoperations.h"

#include <KLocalizedString>

#include <QCoreApplication>
#include <QFutureWatcher>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QtConcurrent>

#include <algorithm>

namespace
{
constexpr qint64 MaximumAge = 5 * 60 * 1000;
}

LfsLocks *LfsLocks::of(const QString &root)
{
    static QHash<QString, QPointer<LfsLocks>> all;
    QPointer<LfsLocks> &locks = all[root];
    if (!locks) {
        locks = new LfsLocks(root);
    }
    return locks;
}

LfsLocks::LfsLocks(const QString &root)
    : QObject(QCoreApplication::instance())
    , m_root(root)
{
    connect(GitOperations::instance(), &GitOperations::runningChanged, this, [this](const QString &changedRoot) {
        if (changedRoot == m_root) {
            m_age.invalidate(); // others may have locked something
        }
    });
}

LfsLocks::~LfsLocks() = default;

QString LfsLocks::root() const
{
    return m_root;
}

QList<GitRepository::LfsLock> LfsLocks::locks() const
{
    return m_list.locks;
}

GitRepository::LfsLock LfsLocks::lockOf(const QString &path) const
{
    const auto position = m_positions.constFind(path);
    return position == m_positions.constEnd() ? GitRepository::LfsLock() : m_list.locks.at(*position);
}

QString LfsLocks::description(const QString &path) const
{
    const GitRepository::LfsLock lock = lockOf(path);
    if (lock.id.isEmpty()) {
        return QString();
    }
    const QString time = QLocale().toString(lock.time.toLocalTime(), QLocale::ShortFormat);
    return lock.ours ? i18nc("@info Git LFS, %1 is a time", "Locked by you since %1", time)
                     : i18nc("@info Git LFS, %1 is a user name, %2 a time", "Locked by %1 since %2", lock.owner, time);
}

bool LfsLocks::isBusy() const
{
    return m_running > 0 || m_refreshing;
}

QString LfsLocks::error() const
{
    return m_list.error;
}

bool LfsLocks::isKnown() const
{
    return m_known;
}

void LfsLocks::refreshIfOld()
{
    if (!m_age.isValid() || m_age.hasExpired(MaximumAge)) {
        refresh();
    }
}

void LfsLocks::refresh()
{
    if (m_refreshing) {
        return;
    }
    m_refreshing = true;
    m_age.start(); // also if it fails: no queries all the time while offline
    auto *watcher = new QFutureWatcher<GitRepository::LfsLockList>(this);
    connect(watcher, &QFutureWatcher<GitRepository::LfsLockList>::finished, this, [this, watcher]() {
        watcher->deleteLater();
        m_refreshing = false;
        apply(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([root = m_root]() {
        return GitRepository(root).lfsLocks();
    }));
    Q_EMIT changed();
}

void LfsLocks::apply(const GitRepository::LfsLockList &list)
{
    m_list = list;
    m_known = m_known || list.error.isEmpty();
    m_positions.clear();
    for (qsizetype i = 0; i < m_list.locks.size(); ++i) {
        m_positions.insert(m_list.locks.at(i).path, i);
    }
    Q_EMIT changed();
}

void LfsLocks::run(const std::function<QString(const GitRepository &)> &operation, const std::function<void(const QString &)> &finished)
{
    ++m_running;
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, finished]() {
        watcher->deleteLater();
        --m_running;
        refresh(); // also after an error: some of the files may have worked
        finished(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([root = m_root, operation]() {
        return operation(GitRepository(root));
    }));
    Q_EMIT changed();
}

void LfsLocks::lock(const QStringList &paths, QWidget *window)
{
    run(
        [paths](const GitRepository &repository) {
            return repository.lockLfsFiles(paths);
        },
        [root = m_root, paths, window = QPointer<QWidget>(window)](const QString &error) {
            GitOperations::instance()->notifyChanged(root,
                                                     error.isEmpty() ? i18ncp("@info:status", "Locked %1 file.", "Locked %1 files.", int(paths.size()))
                                                                     : QString());
            if (!error.isEmpty()) {
                QMessageBox::warning(window, i18nc("@title:window", "Git LFS"), error);
            }
        });
}

void LfsLocks::unlock(const QList<GitRepository::LfsLock> &locks, QWidget *window)
{
    const auto unlockNow = [this](const QList<GitRepository::LfsLock> &locks, bool force, const std::function<void(const QString &)> &failed) {
        run(
            [locks, force](const GitRepository &repository) {
                return repository.unlockLfsFiles(locks, force);
            },
            [root = m_root, count = int(locks.size()), failed](const QString &error) {
                GitOperations::instance()->notifyChanged(root,
                                                         error.isEmpty() ? i18ncp("@info:status", "Unlocked %1 file.", "Unlocked %1 files.", count)
                                                                         : QString());
                if (!error.isEmpty()) {
                    failed(error);
                }
            });
    };
    const QPointer<QWidget> parent(window);
    const auto showError = [parent](const QString &error) {
        QMessageBox::warning(parent, i18nc("@title:window", "Git LFS"), error);
    };
    /// @return Whether the user agrees.
    const auto confirm = [parent](const QString &text, const QString &button) {
        QMessageBox question(QMessageBox::Warning, i18nc("@title:window", "Git LFS"), text, QMessageBox::Cancel, parent);
        question.setTextFormat(Qt::PlainText);
        QPushButton *agree = question.addButton(button, QMessageBox::DestructiveRole);
        question.setDefaultButton(QMessageBox::Cancel);
        question.exec();
        return question.clickedButton() == agree;
    };

    QStringList owners;
    for (const GitRepository::LfsLock &lock : locks) {
        if (!lock.ours && !owners.contains(lock.owner)) {
            owners.append(lock.owner);
        }
    }
    if (!owners.isEmpty()) {
        const QString text = locks.size() == 1 ? i18nc("@info %1 is a file, %2 a user name",
                                                       "“%1” is locked by %2, who may be working on it. Remove the lock?",
                                                       locks.constFirst().path,
                                                       owners.constFirst())
                                               : i18nc("@info %1 are user names",
                                                       "There are locks of %1 among these, who may be working on the files. Remove the locks?",
                                                       owners.join(QLatin1String(", ")));
        if (confirm(text, i18nc("@action:button", "Force Unlock"))) {
            unlockNow(locks, true, showError);
        }
        return;
    }
    unlockNow(locks, false, [this, self = QPointer<LfsLocks>(this), locks, unlockNow, showError, confirm](const QString &error) {
        // Git's and Git LFS' messages are not translated (LC_ALL=C.UTF-8).
        if (!error.contains(QLatin1String("uncommitted changes"))) {
            showError(error);
            return;
        }
        const bool agreed = confirm(i18nc("@info", "There are changes that are not committed yet. Without the lock somebody else can change the file as well."),
                                    i18nc("@action:button", "Unlock Anyway"));
        if (agreed && self) {
            // Some may be unlocked already.
            QList<GitRepository::LfsLock> remaining;
            const GitRepository::LfsLockList now = GitRepository(m_root).cachedLfsLocks();
            std::copy_if(locks.cbegin(), locks.cend(), std::back_inserter(remaining), [&now](const GitRepository::LfsLock &lock) {
                return std::any_of(now.locks.cbegin(), now.locks.cend(), [&lock](const GitRepository::LfsLock &other) {
                    return other.id == lock.id;
                });
            });
            unlockNow(remaining, true, showError);
        }
    });
}

#include "moc_lfslocks.cpp"
