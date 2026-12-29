/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_REFDIALOGS_H
#define ORCINUSGIT_REFDIALOGS_H

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

/**
 * Asks for the name and the start of a new branch. See docs/design/07-branches.md.
 */
class NewBranchDialog : public QDialog
{
    Q_OBJECT

public:
    /// @param base Where the branch starts, e.g. a commit of the log; empty for a choice that starts at the current commit.
    explicit NewBranchDialog(const QString &root, const QString &base = QString(), QWidget *parent = nullptr);
    ~NewBranchDialog() override;

    void setName(const QString &name);
    void setBase(const QString &base);
    void setSwitching(bool switching);

    /// Creates the branch, and switches to it if chosen (in a job). @return An error, or an empty string.
    QString create();

    /// Asks, then creates it.
    static void createBranch(const QString &root, QWidget *window, const QString &base = QString());

private:
    void updateButton();

    const QString m_root;
    QStringList m_tags;
    QLabel *m_warning = nullptr;
    QLineEdit *m_name = nullptr;
    QComboBox *m_base = nullptr;
    QCheckBox *m_switch = nullptr;
    QPushButton *m_create = nullptr;
};

/**
 * Asks for the name and the message of a new tag, and whether to push it.
 */
class NewTagDialog : public QDialog
{
    Q_OBJECT

public:
    /// @param commit The commit to tag; the current one if empty.
    explicit NewTagDialog(const QString &root, const QString &commit = QString(), QWidget *parent = nullptr);
    ~NewTagDialog() override;

    void setName(const QString &name);
    void setMessage(const QString &message);
    void setPushing(bool pushing);

    /// Creates the tag, and pushes it if chosen (in a job). @return An error, or an empty string.
    QString create();

    /// Asks, then creates it.
    static void createTag(const QString &root, QWidget *window, const QString &commit = QString());

private:
    const QString m_root;
    const QString m_commit;
    QString m_remote;
    QStringList m_branches;
    QLabel *m_warning = nullptr;
    QLineEdit *m_name = nullptr;
    QPlainTextEdit *m_message = nullptr;
    QCheckBox *m_push = nullptr;
    QPushButton *m_create = nullptr;
};

#endif
