/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "changeactions.h"

#include "gitoperations.h"
#include "gitrepository.h"
#include "revertdialog.h"

#include <KLocalizedString>

#include <QAction>
#include <QApplication>
#include <QIcon>
#include <QMessageBox>
#include <QPushButton>

#include <algorithm>

namespace
{
bool isChange(KVersionControlPlugin::ItemVersion version)
{
    switch (version) {
    case KVersionControlPlugin::LocallyModifiedVersion:
    case KVersionControlPlugin::LocallyModifiedUnstagedVersion:
    case KVersionControlPlugin::AddedVersion:
    case KVersionControlPlugin::RemovedVersion:
    case KVersionControlPlugin::MissingVersion:
        return true;
    default:
        return false;
    }
}
}

ChangeActions::ChangeActions(QObject *parent)
    : QObject(parent)
{
    m_revert = new QAction(QIcon::fromTheme(QStringLiteral("edit-undo")), i18nc("@action:inmenu Git: undo the changes since the last commit", "Revert…"), this);
    m_revert->setObjectName(QStringLiteral("gitRevert"));
    connect(m_revert, &QAction::triggered, this, [this]() {
        RevertDialog::open(m_root, QApplication::activeWindow(), m_paths);
    });
    m_undoAdd = new QAction(QIcon::fromTheme(QStringLiteral("list-remove")), i18nc("@action:inmenu Git: the file is no longer added", "Undo Add"), this);
    m_undoAdd->setObjectName(QStringLiteral("gitUndoAdd"));
    connect(m_undoAdd, &QAction::triggered, this, &ChangeActions::undoAdd);
    m_stopVersioning = new QAction(QIcon::fromTheme(QStringLiteral("vcs-removed")), QString(), this);
    m_stopVersioning->setObjectName(QStringLiteral("gitStopVersioning"));
    connect(m_stopVersioning, &QAction::triggered, this, &ChangeActions::stopVersioning);
}

ChangeActions::~ChangeActions() = default;

QList<QAction *> ChangeActions::actionsFor(const QString &root, const QList<Item> &items)
{
    m_root = root;
    m_paths.clear();
    if (root.isEmpty() || items.isEmpty()) {
        return {};
    }
    for (const Item &item : items) {
        m_paths.append(item.path);
    }
    const bool enabled = !GitOperations::instance()->isRunning(root);
    for (QAction *action : {m_revert, m_undoAdd, m_stopVersioning}) {
        action->setEnabled(enabled);
    }

    QList<QAction *> actions;
    if (std::any_of(items.cbegin(), items.cend(), [](const Item &item) {
            return isChange(item.version);
        })) {
        actions.append(m_revert);
    }
    if (std::all_of(items.cbegin(), items.cend(), [](const Item &item) {
            return item.version == KVersionControlPlugin::AddedVersion && !item.path.endsWith(QLatin1Char('/'));
        })) {
        actions.append(m_undoAdd);
    }
    const bool versioned = std::all_of(items.cbegin(), items.cend(), [](const Item &item) {
        switch (item.version) {
        case KVersionControlPlugin::NormalVersion:
        case KVersionControlPlugin::LocallyModifiedVersion:
        case KVersionControlPlugin::LocallyModifiedUnstagedVersion:
            return true;
        default:
            return false;
        }
    });
    if (versioned) {
        const bool several = items.size() > 1 || items.constFirst().path.endsWith(QLatin1Char('/'));
        m_stopVersioning->setText(several ? i18nc("@action:inmenu Git: git forgets the files, they stay on the disk", "Stop Versioning (Keep Files)")
                                          : i18nc("@action:inmenu Git: git forgets the file, it stays on the disk", "Stop Versioning (Keep File)"));
        actions.append(m_stopVersioning);
    }
    return actions;
}

void ChangeActions::undoAdd()
{
    GitRepository::RevertPlan plan;
    plan.unadded = m_paths;
    const QString error = GitRepository(m_root).revert(plan);
    if (!error.isEmpty()) {
        QMessageBox::warning(QApplication::activeWindow(), i18nc("@title:window", "Undo Add"), error);
        return;
    }
    GitOperations::instance()->notifyChanged(m_root,
                                             i18ncp("@info:status",
                                                    "%1 file is no longer added. It stays on the disk.",
                                                    "%1 files are no longer added. They stay on the disk.",
                                                    int(m_paths.size())));
}

void ChangeActions::stopVersioning()
{
    const QString root = m_root;
    const QStringList paths = m_paths;
    const QString what = paths.size() == 1 ? paths.constFirst() : i18ncp("@info", "%1 item", "%1 items", int(paths.size()));
    QMessageBox question(QMessageBox::Question,
                         i18nc("@title:window", "Stop Versioning"),
                         i18nc("@info %1 is a file name or a number of items",
                               "Git stops versioning %1. Your copy stays on the disk.\n\n"
                               "When you commit this, it is deleted in the repository, and for everybody who gets the commit.",
                               what),
                         QMessageBox::NoButton,
                         QApplication::activeWindow());
    question.setTextFormat(Qt::PlainText);
    QPushButton *ignore = question.addButton(i18nc("@action:button", "Stop Versioning and Ignore"), QMessageBox::AcceptRole);
    QPushButton *stop = question.addButton(i18nc("@action:button", "Stop Versioning"), QMessageBox::AcceptRole);
    question.addButton(QMessageBox::Cancel);
    question.setDefaultButton(QMessageBox::Cancel);
    question.exec();
    if (question.clickedButton() != ignore && question.clickedButton() != stop) {
        return;
    }
    const GitRepository repository(root);
    QString error = repository.stopVersioning(paths);
    if (error.isEmpty() && question.clickedButton() == ignore) {
        QStringList patterns;
        for (const QString &path : paths) {
            patterns.append(GitRepository::ignorePattern(path));
        }
        error = repository.ignore(patterns);
    }
    if (!error.isEmpty()) {
        QMessageBox::warning(QApplication::activeWindow(), i18nc("@title:window", "Stop Versioning"), error);
    }
    GitOperations::instance()->notifyChanged(root,
                                             error.isEmpty() ? i18ncp("@info:status",
                                                                      "Git no longer versions %1 item. The next commit deletes it in the repository.",
                                                                      "Git no longer versions %1 items. The next commit deletes them in the repository.",
                                                                      int(paths.size()))
                                                             : QString());
}

#include "moc_changeactions.cpp"
