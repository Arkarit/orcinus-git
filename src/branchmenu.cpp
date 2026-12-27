/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "branchmenu.h"

#include "gitoperations.h"
#include "gitrepository.h"
#include "mergedialog.h"

#include <KLocalizedString>

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>

namespace
{
constexpr int MaximumRemoteBranches = 40;

/// For the text of an action: '&' would mark a shortcut.
QString actionText(QString branch)
{
    return branch.replace(QLatin1Char('&'), QLatin1String("&&"));
}
}

BranchMenu::BranchMenu(QWidget *parent)
    : QMenu(i18nc("@title:menu Git", "&Branches"), parent)
{
    setIcon(QIcon::fromTheme(QStringLiteral("vcs-branch")));
    connect(this, &QMenu::aboutToShow, this, &BranchMenu::populate);
}

BranchMenu::~BranchMenu() = default;

void BranchMenu::setRoot(const QString &root)
{
    m_root = root;
}

void BranchMenu::populate()
{
    // The submenus are children of this menu; clear() deletes only the actions.
    qDeleteAll(findChildren<QMenu *>(Qt::FindDirectChildrenOnly));
    clear();
    if (m_root.isEmpty()) {
        return;
    }
    const bool busy = GitOperations::instance()->isRunning(m_root);
    const QList<GitRepository::Branch> branches = GitRepository(m_root).branches();

    auto *remoteMenu = new QMenu(i18nc("@title:menu Git", "Switch to &Remote Branch"), this);
    auto *deleteMenu = new QMenu(i18nc("@title:menu Git", "&Delete Branch"), this);
    deleteMenu->setIcon(QIcon::fromTheme(QStringLiteral("vcs-branch-delete")));
    int hidden = 0;
    for (const GitRepository::Branch &branch : branches) {
        if (branch.remote) {
            if (remoteMenu->actions().size() >= MaximumRemoteBranches) {
                ++hidden;
                continue;
            }
            QAction *action = remoteMenu->addAction(actionText(branch.name));
            connect(action, &QAction::triggered, this, [this, name = branch.name]() {
                switchTo({QStringLiteral("--track"), name});
            });
            continue;
        }
        QAction *action = addAction(actionText(branch.name));
        action->setCheckable(true);
        action->setChecked(branch.current);
        action->setEnabled(!busy);
        if (!branch.current) {
            connect(action, &QAction::triggered, this, [this, name = branch.name]() {
                switchTo({name});
            });
            QAction *deleteAction = deleteMenu->addAction(actionText(branch.name));
            connect(deleteAction, &QAction::triggered, this, [this, name = branch.name]() {
                deleteBranch(name);
            });
        }
    }
    if (hidden > 0) {
        remoteMenu->addAction(i18ncp("@item:inmenu", "%1 older branch is not shown", "%1 older branches are not shown", hidden))->setEnabled(false);
    }

    addSeparator();
    QAction *createAction =
        addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18nc("@action:inmenu Git", "&New Branch…"), this, &BranchMenu::createBranch);
    createAction->setEnabled(!busy);
    addMenu(remoteMenu)->setEnabled(!busy && !remoteMenu->isEmpty());
    addMenu(deleteMenu)->setEnabled(!busy && !deleteMenu->isEmpty());

    addSeparator();
    const GitRepository::Pending pending = GitRepository(m_root).pending();
    if (pending == GitRepository::Pending::Merge || pending == GitRepository::Pending::CherryPick || pending == GitRepository::Pending::Revert) {
        QAction *abortAction =
            addAction(QIcon::fromTheme(QStringLiteral("dialog-cancel")),
                      pending == GitRepository::Pending::Merge ? i18nc("@action:inmenu Git", "&Abort Merge…") : i18nc("@action:inmenu Git", "&Abort…"));
        abortAction->setObjectName(QStringLiteral("gitAbortPending"));
        abortAction->setEnabled(!busy);
        connect(abortAction, &QAction::triggered, this, [this]() {
            MergeDialog::abortPending(m_root, parentWidget());
        });
    } else {
        QAction *mergeAction = addAction(QIcon::fromTheme(QStringLiteral("vcs-merge")), i18nc("@action:inmenu Git", "&Merge…"));
        mergeAction->setObjectName(QStringLiteral("gitMerge"));
        mergeAction->setEnabled(!busy && pending == GitRepository::Pending::None);
        connect(mergeAction, &QAction::triggered, this, [this]() {
            MergeDialog::merge(m_root, parentWidget());
        });
    }
}

void BranchMenu::switchTo(const QStringList &arguments)
{
    GitOperations::instance()->start(GitJob::Operation::SwitchBranch, m_root, arguments, parentWidget());
}

void BranchMenu::createBranch()
{
    const QString root = m_root;
    const GitRepository repository(root);
    const QString current = repository.currentBranch();

    QDialog dialog(parentWidget());
    dialog.setObjectName(QStringLiteral("gitNewBranchDialog"));
    dialog.setWindowTitle(i18nc("@title:window", "New Git Branch"));
    auto *layout = new QFormLayout(&dialog);
    auto *label = new QLabel(
        current.isEmpty() ? i18nc("@info", "The new branch starts at the current commit.")
                          : i18nc("@info %1 is a branch", "The new branch starts at the current commit of “%1”. Your changes stay as they are.", current));
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    layout->addRow(label);
    auto *name = new QLineEdit;
    layout->addRow(i18nc("@label:textbox", "Name:"), name);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton *create = buttons->button(QDialogButtonBox::Ok);
    create->setText(i18nc("@action:button", "Create and Switch"));
    create->setEnabled(false);
    layout->addRow(buttons);
    connect(name, &QLineEdit::textChanged, create, [&repository, create](const QString &text) {
        create->setEnabled(!text.isEmpty() && repository.isValidBranchName(text));
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    GitOperations::instance()->start(GitJob::Operation::SwitchBranch, root, {QStringLiteral("--create"), name->text()}, parentWidget());
}

void BranchMenu::deleteBranch(const QString &name)
{
    const QString root = m_root;
    const auto ask = [this](const QString &text, const QString &button) {
        QMessageBox question(QMessageBox::Warning, i18nc("@title:window", "Delete Git Branch"), text, QMessageBox::Cancel, parentWidget());
        question.setTextFormat(Qt::PlainText);
        QPushButton *accept = question.addButton(button, QMessageBox::DestructiveRole);
        accept->setObjectName(QStringLiteral("gitDeleteButton"));
        accept->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
        question.setDefaultButton(QMessageBox::Cancel);
        question.exec();
        return question.clickedButton() == accept;
    };

    if (!ask(i18nc("@info", "Delete the local branch “%1”? The branch on a remote repository stays.", name), i18nc("@action:button", "Delete"))) {
        return;
    }
    const GitRepository repository(root);
    QString error = repository.deleteBranch(name, GitRepository::Deletion::OnlyMerged);
    if (error.contains(QLatin1String("not fully merged"))) {
        if (!ask(i18nc("@info", "The branch “%1” has commits that are in no other branch it was compared with. They will be lost when you delete it.", name),
                 i18nc("@action:button", "Delete Anyway"))) {
            return;
        }
        error = repository.deleteBranch(name, GitRepository::Deletion::Always);
    }
    if (!error.isEmpty()) {
        QMessageBox::warning(parentWidget(), i18nc("@title:window", "Delete Git Branch"), error);
        return;
    }
    GitOperations::instance()->notifyChanged(root, i18nc("@info:status", "Deleted the branch %1.", name));
}

#include "moc_branchmenu.cpp"
