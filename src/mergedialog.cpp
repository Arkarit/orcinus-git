/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "mergedialog.h"

#include "gitoperations.h"
#include "gitrepository.h"

#include <KLocalizedString>
#include <KMessageWidget>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

MergeDialog::MergeDialog(const QString &root, QWidget *parent)
    : QDialog(parent)
    , m_root(root)
{
    setObjectName(QStringLiteral("gitMergeDialog"));
    setWindowTitle(i18nc("@title:window", "Git Merge"));
    const GitRepository repository(root);
    const QString current = repository.currentBranch();

    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    m_branches = new QComboBox;
    m_branches->setObjectName(QStringLiteral("gitMergeBranch"));
    m_branches->setMinimumContentsLength(30);
    const QList<GitRepository::Branch> branches = repository.branches();
    for (const GitRepository::Branch &branch : branches) {
        if (!branch.current && !branch.remote) {
            m_branches->addItem(branch.name, branch.name);
        }
    }
    for (const GitRepository::Branch &branch : branches) {
        if (branch.remote) {
            m_branches->addItem(branch.name, branch.name);
        }
    }
    form->addRow(current.isEmpty() ? i18nc("@label:listbox", "Merge:") : i18nc("@label:listbox %1 is a branch", "Merge into %1:", current), m_branches);
    m_count = new QLabel;
    m_count->setObjectName(QStringLiteral("gitMergeCount"));
    m_count->setEnabled(false); // dimmed
    form->addRow(QString(), m_count);
    layout->addLayout(form);

    m_noFastForward = new QCheckBox(i18nc("@option:check git merge --no-ff", "Always create a merge &commit (no fast forward)"));
    m_noFastForward->setObjectName(QStringLiteral("gitMergeNoFastForward"));
    m_noFastForward->setToolTip(
        i18nc("@info:tooltip", "Otherwise git only moves the branch forward if it has no commits of its own, and the history shows no merge."));
    layout->addWidget(m_noFastForward);
    m_squash = new QCheckBox(i18nc("@option:check git merge --squash", "&Squash: take the changes as one, commit them yourself"));
    m_squash->setObjectName(QStringLiteral("gitMergeSquash"));
    m_squash->setToolTip(
        i18nc("@info:tooltip", "The changes of the branch are put into the files; the next commit has them, without the commits of the branch."));
    layout->addWidget(m_squash);
    connect(m_squash, &QCheckBox::toggled, m_noFastForward, &QWidget::setDisabled);

    const QList<GitStatus::Entry> entries = repository.changes().entries();
    const int changed = int(std::count_if(entries.cbegin(), entries.cend(), [](const GitStatus::Entry &entry) {
        return !entry.untracked && entry.version != KVersionControlPlugin::IgnoredVersion;
    }));
    m_changes = new KMessageWidget(i18ncp("@info",
                                          "%1 file has changes that are not committed. Commit them first, so that a conflict cannot mix them up.",
                                          "%1 files have changes that are not committed. Commit them first, so that a conflict cannot mix them up.",
                                          changed));
    m_changes->setObjectName(QStringLiteral("gitMergeChanges"));
    m_changes->setMessageType(KMessageWidget::Warning);
    m_changes->setWordWrap(true);
    m_changes->setCloseButtonVisible(false);
    m_changes->setVisible(changed > 0);
    layout->addWidget(m_changes);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_merge = buttons->button(QDialogButtonBox::Ok);
    m_merge->setText(i18nc("@action:button", "Merge"));
    m_merge->setIcon(QIcon::fromTheme(QStringLiteral("vcs-merge")));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    connect(m_branches, &QComboBox::currentIndexChanged, this, &MergeDialog::updateCount);
    updateCount();
}

MergeDialog::~MergeDialog() = default;

void MergeDialog::setBranch(const QString &branch)
{
    m_branches->setCurrentIndex(m_branches->findData(branch));
}

QString MergeDialog::branch() const
{
    return m_branches->currentData().toString();
}

QStringList MergeDialog::arguments() const
{
    QStringList arguments;
    if (m_squash->isChecked()) {
        arguments.append(QStringLiteral("--squash"));
    } else if (m_noFastForward->isChecked()) {
        arguments.append(QStringLiteral("--no-ff"));
    }
    arguments.append(branch());
    return arguments;
}

void MergeDialog::updateCount()
{
    const QString name = branch();
    if (name.isEmpty()) {
        m_count->setText(i18nc("@info", "There is no other branch to merge."));
        m_merge->setEnabled(false);
        return;
    }
    const int count = GitRepository(m_root).commitsToMerge(name);
    m_count->setText(count == 0 ? i18nc("@info", "Brings no new commits.") : i18ncp("@info", "Brings %1 commit.", "Brings %1 commits.", count));
    m_merge->setEnabled(count > 0);
}

void MergeDialog::merge(const QString &root, QWidget *window)
{
    if (root.isEmpty() || GitOperations::instance()->isRunning(root)) {
        return;
    }
    MergeDialog dialog(root, window);
    if (dialog.exec() == QDialog::Accepted) {
        GitOperations::instance()->start(GitJob::Operation::Merge, root, dialog.arguments(), window);
    }
}

bool MergeDialog::abortPending(const QString &root, QWidget *window)
{
    const GitRepository repository(root);
    QString text;
    QString button;
    switch (repository.pending()) {
    case GitRepository::Pending::Merge: {
        const QString branch = repository.mergingBranch();
        text = branch.isEmpty()
            ? i18nc("@info", "Abort the merge? The files go back to how they were before it; what you have resolved is lost.")
            : i18nc("@info %1 is a branch", "Abort the merge of %1? The files go back to how they were before it; what you have resolved is lost.", branch);
        button = i18nc("@action:button", "Abort Merge");
        break;
    }
    case GitRepository::Pending::CherryPick:
        text = i18nc("@info", "Abort the cherry-pick? The files go back to how they were before it.");
        button = i18nc("@action:button", "Abort Cherry-Pick");
        break;
    case GitRepository::Pending::Revert:
        text = i18nc("@info", "Abort the revert of the commit? The files go back to how they were before it.");
        button = i18nc("@action:button", "Abort Revert");
        break;
    case GitRepository::Pending::Rebase:
    case GitRepository::Pending::None:
        return false;
    }
    QMessageBox question(QMessageBox::Warning, i18nc("@title:window", "Git"), text, QMessageBox::Cancel, window);
    QPushButton *abort = question.addButton(button, QMessageBox::DestructiveRole);
    question.setDefaultButton(QMessageBox::Cancel);
    question.exec();
    if (question.clickedButton() != abort) {
        return false;
    }
    const QString error = repository.abortPending();
    if (!error.isEmpty()) {
        QMessageBox::warning(window, i18nc("@title:window", "Git"), error);
    }
    GitOperations::instance()->notifyChanged(root, error.isEmpty() ? i18nc("@info:status", "Aborted. The files are as before.") : QString());
    return error.isEmpty();
}

#include "moc_mergedialog.cpp"
