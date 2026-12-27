/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "stashmenu.h"

#include "gitoperations.h"
#include "gitrepository.h"
#include "state.h"

#include <KFormat>
#include <KLocalizedString>

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QIcon>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace
{
constexpr int MaximumShown = 20;

/// For the text of an action: '&' would mark a shortcut, a tab starts the right column.
QString actionText(QString text)
{
    return text.replace(QLatin1Char('&'), QLatin1String("&&")).replace(QLatin1Char('\t'), QLatin1Char(' '));
}

QString shownName(const GitRepository::Stash &stash)
{
    if (!stash.message.isEmpty()) {
        return stash.message;
    }
    return stash.branch.isEmpty() ? i18nc("@item:inmenu changes put aside without a name", "Changes without a branch")
                                  : i18nc("@item:inmenu changes put aside without a name, %1 is a branch", "Changes on %1", stash.branch);
}
}

StashMenu::StashMenu(QWidget *parent)
    : QMenu(i18nc("@title:menu Git: git stash", "Put &Aside"), parent)
{
    setIcon(QIcon::fromTheme(QStringLiteral("vcs-stash")));
    setToolTipsVisible(true);
    connect(this, &QMenu::aboutToShow, this, &StashMenu::populate);
}

StashMenu::~StashMenu() = default;

void StashMenu::setRoot(const QString &root)
{
    m_root = root;
}

void StashMenu::populate()
{
    // The submenus are children of this menu; clear() deletes only the actions.
    qDeleteAll(findChildren<QMenu *>(Qt::FindDirectChildrenOnly));
    clear();
    if (m_root.isEmpty()) {
        return;
    }
    const bool busy = GitOperations::instance()->isRunning(m_root);
    QAction *putAsideAction = addAction(QIcon::fromTheme(QStringLiteral("vcs-stash")), i18nc("@action:inmenu Git: git stash", "Put Changes &Aside…"));
    putAsideAction->setObjectName(QStringLiteral("gitPutAside"));
    putAsideAction->setToolTip(i18nc("@info:tooltip", "The changes are put aside, and the files are as in the last commit"));
    putAsideAction->setEnabled(!busy);
    connect(putAsideAction, &QAction::triggered, this, [this]() {
        putAside(m_root, parentWidget());
    });

    const QList<GitRepository::Stash> stashes = GitRepository(m_root).stashes();
    if (stashes.isEmpty()) {
        return;
    }
    addSection(i18nc("@title:menu section: a click brings changes put aside back", "Bring Back"));
    auto *deleteMenu = new QMenu(i18nc("@title:menu Git: delete changes put aside", "&Delete"), this);
    deleteMenu->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
    const KFormat format;
    for (qsizetype i = 0; i < stashes.size() && i < MaximumShown; ++i) {
        const GitRepository::Stash &stash = stashes.at(i);
        const QString name = shownName(stash);
        const QString date = format.formatRelativeDateTime(stash.date, QLocale::ShortFormat);
        const QString where = stash.branch.isEmpty() ? date : i18nc("@item:inmenu %1 is a branch, %2 a date", "%1, %2", stash.branch, date);
        // After a tab Qt shows it on the right, where shortcuts are.
        QAction *action = addAction(QIcon::fromTheme(QStringLiteral("vcs-stash-pop")), actionText(name) + QLatin1Char('\t') + actionText(where));
        action->setObjectName(QStringLiteral("gitBringBack"));
        action->setData(stash.commit);
        action->setToolTip(i18nc("@info:tooltip", "Brings the changes back; if they conflict, they stay here"));
        action->setEnabled(!busy);
        connect(action, &QAction::triggered, this, [this, commit = stash.commit]() {
            GitOperations::instance()->start(GitJob::Operation::BringBack, m_root, {commit}, parentWidget());
        });
        QAction *deleteAction = deleteMenu->addAction(actionText(name) + QLatin1Char('\t') + actionText(where));
        deleteAction->setData(stash.commit);
        connect(deleteAction, &QAction::triggered, this, [this, commit = stash.commit, name]() {
            deleteStash(commit, name);
        });
    }
    if (stashes.size() > MaximumShown) {
        addAction(i18ncp("@item:inmenu", "%1 older one is not shown", "%1 older ones are not shown", int(stashes.size() - MaximumShown)))->setEnabled(false);
    }
    addSeparator();
    addMenu(deleteMenu)->setEnabled(!busy);
}

GitJob *StashMenu::putAside(const QString &root, QWidget *window)
{
    if (root.isEmpty() || GitOperations::instance()->isRunning(root)) {
        return nullptr;
    }
    QDialog dialog(window);
    dialog.setObjectName(QStringLiteral("gitPutAsideDialog"));
    dialog.setWindowTitle(i18nc("@title:window", "Put Changes Aside"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *name = new QLineEdit;
    name->setObjectName(QStringLiteral("gitPutAsideName"));
    const QString branch = GitRepository(root).currentBranch();
    name->setPlaceholderText(branch.isEmpty() ? i18nc("@info:placeholder", "Changes without a branch")
                                              : i18nc("@info:placeholder %1 is a branch", "Changes on %1", branch));
    name->setMinimumWidth(name->fontMetrics().averageCharWidth() * 45);
    form->addRow(i18nc("@label:textbox", "Name:"), name);
    layout->addLayout(form);
    auto *untracked = new QCheckBox(i18nc("@option:check", "Also &untracked files"));
    untracked->setObjectName(QStringLiteral("gitPutAsideUntracked"));
    KConfigGroup state = stateGroup(QStringLiteral("Put Aside"));
    untracked->setChecked(state.readEntry("Untracked", false));
    layout->addWidget(untracked);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(i18nc("@action:button", "Put Aside"));
    buttons->button(QDialogButtonBox::Ok)->setIcon(QIcon::fromTheme(QStringLiteral("vcs-stash")));
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return nullptr;
    }
    state.writeEntry("Untracked", untracked->isChecked());
    QStringList arguments;
    if (untracked->isChecked()) {
        arguments.append(QStringLiteral("--include-untracked"));
    }
    if (!name->text().trimmed().isEmpty()) {
        arguments += {QStringLiteral("--message"), name->text().trimmed()};
    }
    return GitOperations::instance()->start(GitJob::Operation::PutAside, root, arguments, window);
}

void StashMenu::deleteStash(const QString &commit, const QString &name)
{
    QMessageBox question(QMessageBox::Warning,
                         i18nc("@title:window", "Delete Changes Put Aside"),
                         i18nc("@info %1 is the name of changes put aside", "Delete “%1”? These changes are lost.", name),
                         QMessageBox::Cancel,
                         parentWidget());
    QPushButton *remove = question.addButton(i18nc("@action:button", "Delete"), QMessageBox::DestructiveRole);
    question.setDefaultButton(QMessageBox::Cancel);
    question.exec();
    if (question.clickedButton() != remove) {
        return;
    }
    const QString error = GitRepository(m_root).dropStash(commit);
    if (!error.isEmpty()) {
        QMessageBox::warning(parentWidget(), i18nc("@title:window", "Delete Changes Put Aside"), error);
        return;
    }
    GitOperations::instance()->notifyChanged(m_root, i18nc("@info:status %1 is the name of changes put aside", "Deleted “%1”.", name));
}

#include "moc_stashmenu.cpp"
