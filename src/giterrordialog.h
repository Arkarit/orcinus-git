/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITERRORDIALOG_H
#define ORCINUSGIT_GITERRORDIALOG_H

#include "gitjob.h"

#include <QDialog>

class QPushButton;

/**
 * Says that a fetch, pull, push, switch or LFS download failed: what happened in a sentence where
 * git's output is a known case, git's output itself below it, readable (fixed font, git's own
 * line breaks), and the next step as buttons: Pull after a rejected push, and asking Orcinus' AI
 * assistant about it if there is one.
 */
class GitErrorDialog : public QDialog
{
    Q_OBJECT

public:
    struct Explanation {
        QString text; ///< empty for an unknown case
        bool offerPull = false;
        /// Local changes are in the way of switching the branch: put them aside, then switch.
        bool offerPutAside = false;
        bool untrackedInTheWay = false; ///< then the untracked files are put aside as well
    };
    /// @param output git's output (LC_ALL=C.UTF-8).
    static Explanation explain(GitJob::Operation operation, const QString &output);

    /// @param window The main window, or a widget in it; may be null.
    /// @param arguments The extra arguments of the job, to run it again.
    GitErrorDialog(GitJob::Operation operation, const QString &root, const QString &output, QWidget *window, const QStringList &arguments = {});
    ~GitErrorDialog() override;

    /// Shows it without blocking, deleted when it is closed.
    static GitErrorDialog *show(GitJob::Operation operation, const QString &root, const QString &output, QWidget *window, const QStringList &arguments = {});

private:
    QString headline() const;

    const GitJob::Operation m_operation;
    const QString m_root;
    const QString m_output;
    const QStringList m_arguments;
};

#endif
