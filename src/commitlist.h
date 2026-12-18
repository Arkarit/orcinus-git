/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_COMMITLIST_H
#define ORCINUSGIT_COMMITLIST_H

#include "gitrepository.h"

#include <QTreeWidget>

/// The last commits with labels for their branches and tags, and how long ago they were made.
class CommitList : public QTreeWidget
{
    Q_OBJECT

public:
    explicit CommitList(QWidget *parent = nullptr);

    void setCommits(const QList<GitRepository::Commit> &commits);

    /// @return How long ago @p date was, short enough for a narrow column, e.g. "10 min".
    static QString age(const QDateTime &date, const QDateTime &now);
};

#endif
