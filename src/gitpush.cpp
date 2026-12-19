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

namespace
{
/// Without the hook of Git LFS a push succeeds, but leaves out the content of the files.
/// @return Whether to push.
bool checkLfsHook(const GitRepository &repository, QWidget *window)
{
    GitRepository::LfsHook hook = repository.lfsHook();
    if (hook == GitRepository::LfsHook::Working || !repository.usesLfs()) {
        return true;
    }
    if (hook == GitRepository::LfsHook::Missing && repository.lfsState() == GitRepository::LfsState::Working) {
        // Git LFS does the same by itself with the next file it stores.
        const QString error = repository.setUpLfs();
        hook = repository.lfsHook();
        if (hook == GitRepository::LfsHook::Working) {
            return true;
        }
        if (hook == GitRepository::LfsHook::Missing && !error.isEmpty()) {
            QMessageBox::warning(window, i18nc("@title:window", "Git Push"), error);
            return false;
        }
    }
    const QString text = hook == GitRepository::LfsHook::Foreign
        ? repository.foreignHookText()
        : i18nc("@info", "This repository has files in Git LFS, but Git LFS is not set up. A push does not upload the content of these files.");
    QMessageBox question(QMessageBox::Warning, i18nc("@title:window", "Git Push"), text, QMessageBox::Cancel, window);
    question.setTextFormat(Qt::PlainText);
    question.setTextInteractionFlags(Qt::TextSelectableByMouse); // to copy the line
    // The hook may run Git LFS in a way that its text does not show, e.g. with a hook manager.
    QPushButton *push = question.addButton(i18nc("@action:button", "Push Anyway"), QMessageBox::DestructiveRole);
    question.setDefaultButton(QMessageBox::Cancel);
    question.exec();
    return question.clickedButton() == push;
}
}

void startPush(const QString &root, QWidget *window)
{
    QStringList arguments;
    const GitRepository repository(root);
    if (!checkLfsHook(repository, window)) {
        return;
    }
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

void startLfsDownload(const QString &root, QWidget *window)
{
    const GitRepository repository(root);
    // Without the setup "git lfs pull" succeeds, but leaves the pointers in the folder.
    if (repository.lfsState() == GitRepository::LfsState::NotSetUp) {
        const QString error = repository.setUpLfs();
        if (repository.lfsState() != GitRepository::LfsState::Working) {
            QMessageBox::warning(window, i18nc("@title:window", "Git LFS"), error);
            return;
        }
    }
    if (repository.lfsState() == GitRepository::LfsState::NotInstalled) {
        QMessageBox::warning(window,
                             i18nc("@title:window", "Git LFS"),
                             i18nc("@info", "Git LFS is not installed on this computer. Install the package “git-lfs”."));
        return;
    }
    GitOperations::instance()->start(GitJob::Operation::DownloadLfs, root, {}, window);
}
