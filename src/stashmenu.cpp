/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "stashmenu.h"

#include "gitoperations.h"
#include "gitrepository.h"
#include "stashdialog.h"
#include "stashwindow.h"

#include <KLocalizedString>

#include <QApplication>
#include <QIcon>

namespace
{
/// For the text of an action: '&' would mark a shortcut, a tab would start the right column.
QString actionText(QString text)
{
    return text.replace(QLatin1Char('&'), QLatin1String("&&")).replace(QLatin1Char('\t'), QLatin1Char(' '));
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
    if (!stashes.isEmpty()) {
        // Only the newest one, as on a stack; the window has all of them.
        const GitRepository::Stash &newest = stashes.constFirst();
        const QString name = fontMetrics().elidedText(StashWindow::shownName(newest), Qt::ElideMiddle, fontMetrics().averageCharWidth() * 45);
        QAction *popAction = addAction(QIcon::fromTheme(QStringLiteral("vcs-stash-pop")),
                                       i18nc("@action:inmenu Git: bring back the newest stash and delete it, %1 is its name", "&Pop “%1”", actionText(name)));
        popAction->setObjectName(QStringLiteral("gitPopStash"));
        popAction->setToolTip(i18nc("@info:tooltip", "Bring the changes of the newest stash back and delete it; if they conflict, it is kept"));
        popAction->setEnabled(!busy);
        connect(popAction, &QAction::triggered, this, [this, commit = newest.commit]() {
            GitOperations::instance()->start(GitJob::Operation::PopStash, m_root, {commit}, dialogParent());
        });
    }
    QAction *listAction = addAction(QIcon::fromTheme(QStringLiteral("view-list-details")), i18nc("@action:inmenu Git", "Stash &List…"));
    listAction->setObjectName(QStringLiteral("gitStashList"));
    listAction->setToolTip(i18nc("@info:tooltip", "Look into the stashes, apply or delete them"));
    listAction->setEnabled(!stashes.isEmpty());
    connect(listAction, &QAction::triggered, this, [this]() {
        StashWindow::open(m_root, dialogParent());
    });
}

QWidget *StashMenu::dialogParent() const
{
    // The one in the context menu belongs to no window.
    return parentWidget() ? parentWidget() : QApplication::activeWindow();
}

#include "moc_stashmenu.cpp"
