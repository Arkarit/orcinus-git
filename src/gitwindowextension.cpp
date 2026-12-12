/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitwindowextension.h"

#include "gitoperations.h"
#include "gitrepository.h"

#include <KLocalizedString>

#include <Orcinus/WindowContext>

#include <QAction>
#include <QDir>
#include <QIcon>
#include <QMessageBox>
#include <QPushButton>

GitWindowExtension::GitWindowExtension(Orcinus::WindowContext *context)
    : Orcinus::WindowExtension(context)
{
    m_actions = {
        createAction(QStringLiteral("fetch"),
                     QStringLiteral("cloud-download"),
                     i18nc("@action:inmenu Git", "&Fetch"),
                     i18nc("@info:tooltip", "Get the new commits of the remote repository without changing your files"),
                     GitJob::Operation::Fetch),
        createAction(QStringLiteral("pull"),
                     QStringLiteral("vcs-pull"),
                     i18nc("@action:inmenu Git", "Pu&ll"),
                     i18nc("@info:tooltip", "Get the new commits of the remote repository and bring them into the current branch"),
                     GitJob::Operation::Pull),
        createAction(QStringLiteral("push"),
                     QStringLiteral("vcs-push"),
                     i18nc("@action:inmenu Git", "&Push"),
                     i18nc("@info:tooltip", "Send the commits of the current branch to the remote repository"),
                     GitJob::Operation::Push),
    };
    connect(context, &Orcinus::WindowContext::urlChanged, this, &GitWindowExtension::updateRepository);
    connect(GitOperations::instance(), &GitOperations::runningChanged, this, &GitWindowExtension::updateActions);
    updateRepository();
}

GitWindowExtension::~GitWindowExtension() = default;

QList<QAction *> GitWindowExtension::actions() const
{
    return m_actions;
}

QString GitWindowExtension::menuTitle() const
{
    return i18nc("@title:menu", "&Git");
}

QAction *GitWindowExtension::createAction(const QString &id, const QString &icon, const QString &text, const QString &toolTip, GitJob::Operation operation)
{
    auto *action = new QAction(QIcon::fromTheme(icon), text, this);
    action->setObjectName(id);
    action->setToolTip(toolTip);
    connect(action, &QAction::triggered, this, [this, operation]() {
        run(operation);
    });
    return action;
}

void GitWindowExtension::updateRepository()
{
    const QUrl url = context()->url();
    const QString root = url.isLocalFile() ? GitRepository::findRoot(url.toLocalFile()) : QString();
    // Without symbolic links, like git: the same repository has the same path in every window.
    m_root = root.isEmpty() ? QString() : QDir(root).canonicalPath();
    updateActions();
}

void GitWindowExtension::updateActions()
{
    const bool enabled = !m_root.isEmpty() && !GitOperations::instance()->isRunning(m_root);
    for (QAction *action : std::as_const(m_actions)) {
        action->setEnabled(enabled);
    }
}

void GitWindowExtension::run(GitJob::Operation operation)
{
    // The view may show another folder by the time a dialog is closed.
    const QString root = m_root;
    if (root.isEmpty()) {
        return;
    }

    QStringList arguments;
    if (operation == GitJob::Operation::Push) {
        const GitRepository repository(root);
        if (repository.pushNeedsUpstream()) {
            const QString branch = repository.currentBranch();
            const QString remote = repository.defaultPushRemote();
            if (remote.isEmpty()) {
                QMessageBox::warning(
                    context()->window(),
                    i18nc("@title:window", "Git Push"),
                    i18nc("@info", "It is not clear where to push the branch “%1”: there is no remote repository, or several without a default.", branch));
                return;
            }
            QMessageBox question(QMessageBox::Question,
                                 i18nc("@title:window", "Git Push"),
                                 i18nc("@info", "The branch “%1” does not exist on a remote repository yet. Publish it to “%2”?", branch, remote),
                                 QMessageBox::Cancel,
                                 context()->window());
            question.setTextFormat(Qt::PlainText);
            QPushButton *publish = question.addButton(i18nc("@action:button", "Publish"), QMessageBox::AcceptRole);
            publish->setIcon(QIcon::fromTheme(QStringLiteral("vcs-push")));
            question.setDefaultButton(publish);
            question.exec();
            if (question.clickedButton() != publish) {
                return;
            }
            arguments = {QStringLiteral("--set-upstream"), remote, branch};
        }
    }
    GitOperations::instance()->start(operation, root, arguments, context()->window());
}

#include "moc_gitwindowextension.cpp"
