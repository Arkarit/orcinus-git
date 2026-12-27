/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_MERGEDIALOG_H
#define ORCINUSGIT_MERGEDIALOG_H

#include <QDialog>

class KMessageWidget;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;

/**
 * Asks which branch to merge into the current one, and how. See docs/design/07-branches.md.
 */
class MergeDialog : public QDialog
{
    Q_OBJECT

public:
    explicit MergeDialog(const QString &root, QWidget *parent = nullptr);
    ~MergeDialog() override;

    void setBranch(const QString &branch);
    QString branch() const;
    /// The extra arguments of the merge job: the options, then the branch.
    QStringList arguments() const;

    /// Asks, then merges. Aborts a merge (cherry-pick, revert) in progress after a question.
    static void merge(const QString &root, QWidget *window);
    /// @return Whether it was aborted.
    static bool abortPending(const QString &root, QWidget *window);

private:
    void updateCount();

    const QString m_root;
    QComboBox *m_branches = nullptr;
    QLabel *m_count = nullptr;
    QCheckBox *m_noFastForward = nullptr;
    QCheckBox *m_squash = nullptr;
    KMessageWidget *m_changes = nullptr;
    QPushButton *m_merge = nullptr;
};

#endif
