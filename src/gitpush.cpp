/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitpush.h"

#include "gitoperations.h"
#include "gitrepository.h"

#include <KLocalizedString>

#include <QIcon>
#include <QMessageBox>
#include <QPushButton>

void startPush(const QString &root, QWidget *window)
{
    QStringList arguments;
    const GitRepository repository(root);
    if (repository.pushNeedsUpstream()) {
        const QString branch = repository.currentBranch();
        const QString remote = repository.defaultPushRemote();
        if (remote.isEmpty()) {
            QMessageBox::warning(
                window,
                i18nc("@title:window", "Git Push"),
                i18nc("@info", "It is not clear where to push the branch “%1”: there is no remote repository, or several without a default.", branch));
            return;
        }
        QMessageBox question(QMessageBox::Question,
                             i18nc("@title:window", "Git Push"),
                             i18nc("@info", "The branch “%1” does not exist on a remote repository yet. Publish it to “%2”?", branch, remote),
                             QMessageBox::Cancel,
                             window);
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
    GitOperations::instance()->start(GitJob::Operation::Push, root, arguments, window);
}
