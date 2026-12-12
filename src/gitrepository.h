/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITREPOSITORY_H
#define ORCINUSGIT_GITREPOSITORY_H

#include "gitstatus.h"

#include <QString>
#include <QStringList>

class QProcess;

/**
 * Runs git for one working tree. Every call blocks until git is done; the plugin calls the
 * status from the thread in which the file manager collects the states of the items.
 */
class GitRepository
{
public:
    /// The working tree whose root is @p root (as returned by topLevel()).
    explicit GitRepository(const QString &root);

    /// @return The root of the working tree that contains @p directory, or an empty string.
    static QString topLevel(const QString &directory);

    /// Like topLevel(), but only looks for ".git" and does not start git: for the GUI thread.
    static QString findRoot(const QString &directory);

    /// Prepares @p process to run git in @p workingDirectory: plain English messages, no prompts.
    static void setUpProcess(QProcess *process, const QString &workingDirectory);

    QString root() const;

    /// @return The state of the items below @p directory (all if empty), with ignored items.
    GitStatus status(const QString &directory = QString()) const;

    /// @return The name of the current branch, or an empty string when detached.
    QString currentBranch() const;

    /// @return Whether git would refuse a plain push because the current branch has no upstream.
    bool pushNeedsUpstream() const;

    /// @return The remote to publish the current branch to, or an empty string if it is not clear.
    QString defaultPushRemote() const;

    /**
     * Commits @p paths (relative to the root) with @p message. New files among them are added
     * first; other staged changes are not part of the commit.
     * @return An error message, or an empty string on success.
     */
    QString commit(const QStringList &paths, const QString &message) const;

private:
    struct Result {
        bool ok = false;
        QByteArray output;
        QString error;
    };
    QString config(const QString &key) const;
    Result run(const QStringList &arguments, const QByteArray &input = QByteArray()) const;

    QString m_root;
};

#endif
