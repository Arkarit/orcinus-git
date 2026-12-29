/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "stashmenu.h"

#include "gitoperations.h"
#include "gitrepository.h"
#include "stashdialog.h"

#include <KFormat>
#include <KLocalizedString>

#include <QApplication>
#include <QIcon>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>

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
    return stash.branch.isEmpty() ? i18nc("@item:inmenu a stash without a name", "Changes without a branch")
                                  : i18nc("@item:inmenu a stash without a name, %1 is a branch", "Changes on %1", stash.branch);
}
}

StashMenu::StashMenu(QWidget *parent)
    : QMenu(i18nc("@title:menu Git", "&Stash"), parent)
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
    QAction *stashAction = addAction(QIcon::fromTheme(QStringLiteral("vcs-stash")), i18nc("@action:inmenu Git", "&Stash Changes…"));
    stashAction->setObjectName(QStringLiteral("gitStashChanges"));
    stashAction->setToolTip(i18nc("@info:tooltip", "Put changes aside; the files are as in the last commit then"));
    stashAction->setEnabled(!busy);
    connect(stashAction, &QAction::triggered, this, [this]() {
        StashDialog::open(m_root, dialogParent());
    });

    const QList<GitRepository::Stash> stashes = GitRepository(m_root).stashes();
    if (stashes.isEmpty()) {
        return;
    }
    addSection(i18nc("@title:menu section: a click brings the changes of a stash back", "Pop Stash"));
    auto *deleteMenu = new QMenu(i18nc("@title:menu Git", "&Delete Stash"), this);
    deleteMenu->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
    const KFormat format;
    for (qsizetype i = 0; i < stashes.size() && i < MaximumShown; ++i) {
        const GitRepository::Stash &stash = stashes.at(i);
        const QString name = shownName(stash);
        const QString date = format.formatRelativeDateTime(stash.date, QLocale::ShortFormat);
        const QString where = stash.branch.isEmpty() ? date : i18nc("@item:inmenu %1 is a branch, %2 a date", "%1, %2", stash.branch, date);
        // After a tab Qt shows it on the right, where shortcuts are.
        QAction *action = addAction(QIcon::fromTheme(QStringLiteral("vcs-stash-pop")), actionText(name) + QLatin1Char('\t') + actionText(where));
        action->setObjectName(QStringLiteral("gitPopStash"));
        action->setData(stash.commit);
        action->setToolTip(i18nc("@info:tooltip", "Brings the changes back and deletes the stash; if they conflict, it stays"));
        action->setEnabled(!busy);
        connect(action, &QAction::triggered, this, [this, commit = stash.commit]() {
            GitOperations::instance()->start(GitJob::Operation::PopStash, m_root, {commit}, dialogParent());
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

QWidget *StashMenu::dialogParent() const
{
    // The one in the context menu belongs to no window.
    return parentWidget() ? parentWidget() : QApplication::activeWindow();
}

void StashMenu::deleteStash(const QString &commit, const QString &name)
{
    QMessageBox question(QMessageBox::Warning,
                         i18nc("@title:window", "Delete Stash"),
                         i18nc("@info %1 is the name of a stash", "Delete the stash “%1”? Its changes are lost.", name),
                         QMessageBox::Cancel,
                         dialogParent());
    QPushButton *remove = question.addButton(i18nc("@action:button", "Delete"), QMessageBox::DestructiveRole);
    question.setDefaultButton(QMessageBox::Cancel);
    question.exec();
    if (question.clickedButton() != remove) {
        return;
    }
    const QString error = GitRepository(m_root).dropStash(commit);
    if (!error.isEmpty()) {
        QMessageBox::warning(dialogParent(), i18nc("@title:window", "Delete Stash"), error);
        return;
    }
    GitOperations::instance()->notifyChanged(m_root, i18nc("@info:status %1 is the name of a stash", "Deleted the stash “%1”.", name));
}

#include "moc_stashmenu.cpp"
