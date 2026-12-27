/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitwindowextension.h"

#include "gitaitools.h"

#include "branchmenu.h"
#include "commitdialog.h"
#include "gitoperations.h"
#include "gitpanel.h"
#include "gitpush.h"
#include "gitrepository.h"
#include "gitsettingspages.h"
#include "logwindow.h"
#include "stashmenu.h"

#include "workingtreewindow.h"

#include <KLocalizedString>

#include <Orcinus/PanelInfo>
#include <Orcinus/WindowContext>

#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QIcon>

namespace
{
QList<GitWindowExtension *> &extensions()
{
    static QList<GitWindowExtension *> list;
    return list;
}
}

GitWindowExtension::GitWindowExtension(Orcinus::WindowContext *context)
    : Orcinus::WindowExtension(context)
{
    extensions().append(this);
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
    auto *commit = new QAction(QIcon::fromTheme(QStringLiteral("vcs-commit")), i18nc("@action:inmenu Git", "&Commit…"), this);
    commit->setObjectName(QStringLiteral("commit"));
    commit->setToolTip(i18nc("@info:tooltip", "Commit changes of the repository"));
    connect(commit, &QAction::triggered, this, [this]() {
        startCommit(m_root, this->context()->window());
    });
    m_actions.prepend(commit);
    m_separator = new QAction(this);
    m_separator->setSeparator(true);
    m_overviewAction = new QAction(QIcon::fromTheme(QStringLiteral("vcs-diff")), i18nc("@action:inmenu Git", "Check for &Modifications…"), this);
    m_overviewAction->setObjectName(QStringLiteral("overview"));
    m_overviewAction->setToolTip(i18nc("@info:tooltip", "Show the changes of the repository in a window of their own"));
    connect(m_overviewAction, &QAction::triggered, this, [this]() {
        WorkingTreeWindow::open(m_root, {}, this->context());
    });
    m_logAction = new QAction(QIcon::fromTheme(QStringLiteral("view-history")), i18nc("@action:inmenu Git", "Show &Log…"), this);
    m_logAction->setObjectName(QStringLiteral("log"));
    m_logAction->setToolTip(i18nc("@info:tooltip", "Show the commits of the repository in a window"));
    connect(m_logAction, &QAction::triggered, this, [this]() {
        LogWindow::open(m_root, {}, this->context()->window());
    });
    m_branchMenu = std::make_unique<BranchMenu>(context->window());
    m_branchAction = m_branchMenu->menuAction();
    m_branchAction->setObjectName(QStringLiteral("branches"));
    m_stashMenu = std::make_unique<StashMenu>(context->window());
    m_stashAction = m_stashMenu->menuAction();
    m_stashAction->setObjectName(QStringLiteral("putAside"));
    connect(context, &Orcinus::WindowContext::urlChanged, this, &GitWindowExtension::updateRepository);
    connect(GitOperations::instance(), &GitOperations::runningChanged, this, &GitWindowExtension::updateActions);
    updateRepository();
}

GitWindowExtension::~GitWindowExtension()
{
    extensions().removeAll(this);
}

Orcinus::WindowContext *GitWindowExtension::contextOf(const QWidget *window)
{
    for (const GitWindowExtension *extension : std::as_const(extensions())) {
        if (window && extension->context()->window() == window) {
            return extension->context();
        }
    }
    return nullptr;
}

void GitWindowExtension::startCommit(const QString &root, QWidget *window, const QStringList &paths)
{
    if (root.isEmpty()) {
        return;
    }
    for (const GitWindowExtension *extension : std::as_const(extensions())) {
        GitPanel *panel = extension->m_panel;
        if (window && extension->context()->window() == window && panel && panel->root() == root && panel->widget()->isVisible()) {
            panel->startCommit(paths);
            return;
        }
    }
    CommitDialog::open(root, window, paths);
}

void GitWindowExtension::showInView(Orcinus::WindowContext *context, const QString &shownRoot, const QString &path)
{
    const QString file = QDir::cleanPath(shownRoot + QLatin1Char('/') + path);
    // The folder of a deleted file may be gone as well.
    QString folder = QFileInfo(file).path();
    while (folder.size() > shownRoot.size() && !QFileInfo::exists(folder)) {
        folder = QFileInfo(folder).path();
    }
    const QUrl folderUrl = QUrl::fromLocalFile(folder);
    if (!context->url().matches(folderUrl, QUrl::StripTrailingSlash)) {
        context->openUrl(folderUrl);
    }
    if (QFileInfo::exists(file) || QFileInfo(file).isSymLink()) {
        context->selectItems({QUrl::fromLocalFile(file)});
    }
}

QList<Orcinus::PanelInfo> GitWindowExtension::panels() const
{
    return {Orcinus::PanelInfo(QStringLiteral("workbench"), i18nc("@title:window", "Git"), QIcon::fromTheme(QStringLiteral("vcs-branch")))};
}

Orcinus::Panel *GitWindowExtension::createPanel(const QString &id)
{
    if (id != QLatin1String("workbench")) {
        return nullptr;
    }
    // In the order in which they are needed; the menu has fetch before pull. Commit has a part of its own.
    const QList<QAction *> actions{m_actions.at(2), m_actions.at(3), m_actions.at(1)};
    m_panel = new GitPanel(context(), actions);
    m_panel->setRepository(m_root, m_shownRoot);
    return m_panel;
}

Orcinus::SettingsPage *GitWindowExtension::createPanelSettingsPage(const QString &id, QWidget *parent)
{
    return id == QLatin1String("workbench") ? new GitPanelSettingsPage(parent) : nullptr;
}

QList<QAction *> GitWindowExtension::actions() const
{
    return m_actions + QList<QAction *>{m_separator, m_overviewAction, m_logAction, m_branchAction, m_stashAction};
}

QString GitWindowExtension::menuTitle() const
{
    return i18nc("@title:menu", "&Git");
}

QList<Orcinus::AiToolInfo> GitWindowExtension::aiTools() const
{
    // Always all of them: the permissions in Orcinus' settings are kept per tool.
    return GitAiTools::tools();
}

void GitWindowExtension::callAiTool(Orcinus::AiToolCall *call)
{
    GitAiTools::call(call, context());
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
    m_shownRoot = url.isLocalFile() ? GitRepository::findRoot(url.toLocalFile()) : QString();
    // Without symbolic links, like git: the same repository has the same path in every window.
    m_root = m_shownRoot.isEmpty() ? QString() : QDir(m_shownRoot).canonicalPath();
    m_branchMenu->setRoot(m_root);
    m_stashMenu->setRoot(m_root);
    if (m_panel) {
        m_panel->setRepository(m_root, m_shownRoot);
    }
    updateActions();
}

void GitWindowExtension::updateActions()
{
    const bool enabled = !m_root.isEmpty() && !GitOperations::instance()->isRunning(m_root);
    for (QAction *action : std::as_const(m_actions)) {
        action->setEnabled(enabled);
    }
    m_branchAction->setEnabled(enabled);
    m_logAction->setEnabled(!m_root.isEmpty());
    m_stashAction->setEnabled(enabled);
    m_overviewAction->setEnabled(!m_root.isEmpty());
}

void GitWindowExtension::run(GitJob::Operation operation)
{
    // The view may show another folder by the time a dialog is closed.
    const QString root = m_root;
    if (root.isEmpty()) {
        return;
    }

    if (operation == GitJob::Operation::Push) {
        startPush(root, context()->window());
    } else {
        GitOperations::instance()->start(operation, root, {}, context()->window());
    }
}

#include "moc_gitwindowextension.cpp"
