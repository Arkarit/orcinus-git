/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitpanel.h"

#include "branchmenu.h"
#include "commitdialog.h"
#include "commitlist.h"
#include "gitfilelist.h"
#include "gitsettings.h"
#include "gitwindowextension.h"
#include "workingtreewindow.h"

#include <KLocalizedString>

#include <Orcinus/WindowContext>

#include <QAction>
#include <QHBoxLayout>
#include <QLabel>
#include <QSplitter>
#include <QStackedWidget>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
QString pendingText(GitRepository::Pending pending)
{
    switch (pending) {
    case GitRepository::Pending::Merge:
        return i18nc("@info", "A merge is in progress. Resolve the conflicts, then commit.");
    case GitRepository::Pending::CherryPick:
        return i18nc("@info", "A cherry-pick is in progress. Resolve the conflicts, then commit.");
    case GitRepository::Pending::Revert:
        return i18nc("@info", "A revert is in progress. Resolve the conflicts, then commit.");
    case GitRepository::Pending::Rebase:
        return i18nc("@info", "A rebase is in progress. Finish it in a terminal (git rebase --continue or --abort).");
    case GitRepository::Pending::None:
        break;
    }
    return QString();
}
}

GitPanel::GitPanel(Orcinus::WindowContext *context, const QList<QAction *> &actions)
    : m_context(context)
    , m_widget(new QStackedWidget)
{
    auto *noRepository = new QLabel(i18nc("@info", "This folder is not in a Git repository."));
    noRepository->setAlignment(Qt::AlignCenter);
    noRepository->setWordWrap(true);
    noRepository->setEnabled(false);
    m_widget->addWidget(noRepository);

    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(4, 4, 4, 2);
    m_branchMenu = new BranchMenu(page);
    m_branch = new QToolButton;
    m_branch->setObjectName(QStringLiteral("gitBranch"));
    m_branch->setIcon(QIcon::fromTheme(QStringLiteral("vcs-branch")));
    m_branch->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_branch->setPopupMode(QToolButton::InstantPopup);
    m_branch->setMenu(m_branchMenu);
    // A long name must not make the panel wide; the tool tip has all of it.
    m_branch->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    header->addWidget(m_branch, 1);
    m_upstream = new QLabel;
    m_upstream->setObjectName(QStringLiteral("gitUpstream"));
    m_upstream->setContentsMargins(6, 0, 4, 0);
    QFont bold = m_upstream->font();
    bold.setBold(true);
    m_upstream->setFont(bold);
    header->addWidget(m_upstream);
    auto *refresh = new QToolButton;
    refresh->setAutoRaise(true);
    refresh->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh")));
    refresh->setToolTip(i18nc("@info:tooltip", "Read the state of the repository again"));
    connect(refresh, &QToolButton::clicked, &m_monitor, &RepositoryMonitor::update);
    header->addWidget(refresh);
    layout->addLayout(header);

    // With text: these are what the panel is there for. What does not fit moves to a menu.
    auto *toolBar = new QToolBar;
    toolBar->setIconSize(QSize(16, 16));
    toolBar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolBar->addActions(actions);
    layout->addWidget(toolBar);

    m_pending = new QLabel;
    m_pending->setObjectName(QStringLiteral("gitPending"));
    m_pending->setWordWrap(true);
    m_pending->setMargin(6);
    m_pending->hide();
    layout->addWidget(m_pending);

    auto *splitter = new QSplitter(Qt::Vertical);
    splitter->setChildrenCollapsible(false);
    auto *changesPart = new QWidget;
    auto *changesLayout = new QVBoxLayout(changesPart);
    changesLayout->setContentsMargins(0, 0, 0, 0);
    changesLayout->setSpacing(0);
    m_changes = new GitFileList(GitFileList::Form::Compact, QStringLiteral("gitChanges"));
    m_changes->setFrameShape(QFrame::NoFrame);
    m_changes->setCommitOffered(true);
    m_changes->setShowInViewOffered(true);
    m_changes->setLinesCounted(true);
    changesLayout->addWidget(m_changes, 1);

    auto *footer = new QHBoxLayout;
    footer->setContentsMargins(2, 2, 6, 2);
    m_commitsToggle = new QToolButton;
    m_commitsToggle->setObjectName(QStringLiteral("gitCommitsToggle"));
    m_commitsToggle->setAutoRaise(true);
    m_commitsToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_commitsToggle->setText(i18nc("@action:button shows or hides a list", "Last Commits"));
    m_commitsToggle->setCheckable(true);
    footer->addWidget(m_commitsToggle);
    footer->addStretch();
    m_lines = new QLabel;
    m_lines->setObjectName(QStringLiteral("gitLines"));
    m_lines->setToolTip(i18nc("@info:tooltip", "Lines added and removed since the last commit"));
    footer->addWidget(m_lines);
    auto *overview = new QToolButton;
    overview->setObjectName(QStringLiteral("gitOverview"));
    overview->setAutoRaise(true);
    overview->setIcon(QIcon::fromTheme(QStringLiteral("window-new")));
    overview->setToolTip(i18nc("@info:tooltip", "Check for Modifications: show the changes in a window of their own"));
    footer->addWidget(overview);
    changesLayout->addLayout(footer);
    splitter->addWidget(changesPart);

    m_commits = new CommitList;
    m_commits->setObjectName(QStringLiteral("gitCommits"));
    m_commits->setFrameShape(QFrame::NoFrame);
    splitter->addWidget(m_commits);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    layout->addWidget(splitter, 1);
    m_widget->addWidget(page);

    connect(m_commitsToggle, &QToolButton::toggled, this, [this](bool shown) {
        GitSettings::instance()->setCommitsShown(shown);
    });
    connect(GitSettings::instance(), &GitSettings::changed, this, &GitPanel::readSettings);
    readSettings();
    connect(overview, &QToolButton::clicked, this, [this]() {
        WorkingTreeWindow::open(m_monitor.root(), {}, m_context);
    });
    connect(m_changes, &GitFileList::showInViewRequested, this, [this](const QString &path) {
        GitWindowExtension::showInView(m_context, m_shownRoot, path);
    });
    connect(m_changes, &GitFileList::commitRequested, this, [this](const QStringList &paths) {
        CommitDialog::commitIn(m_monitor.root(), m_context->window(), paths);
    });
    connect(m_changes, &GitFileList::lineCountsChanged, this, [this]() {
        const GitRepository::LineCount lines = m_changes->totalLines();
        m_lines->setText(lines.added + lines.removed > 0 ? QStringLiteral("+%1 −%2").arg(lines.added).arg(lines.removed) : QString());
    });

    connect(&m_monitor, &RepositoryMonitor::dataRead, this, &GitPanel::show);
    connect(&m_monitor, &RepositoryMonitor::updated, this, &GitPanel::updated);
}

GitPanel::~GitPanel()
{
    delete m_widget.data();
}

QWidget *GitPanel::widget()
{
    return m_widget;
}

void GitPanel::activate()
{
    m_monitor.setActive(true);
}

void GitPanel::deactivate()
{
    m_monitor.setActive(false);
}

void GitPanel::readSettings()
{
    const bool shown = GitSettings::instance()->commitsShown();
    {
        const QSignalBlocker blocker(m_commitsToggle);
        m_commitsToggle->setChecked(shown);
    }
    m_commitsToggle->setArrowType(shown ? Qt::DownArrow : Qt::RightArrow);
    m_commits->setVisible(shown);

    const int count = GitSettings::instance()->commitCount();
    if (count != m_commitCount) {
        m_commitCount = count;
        m_monitor.setCommitCount(count);
        m_monitor.update();
    }
}

void GitPanel::setRepository(const QString &root, const QString &shownRoot)
{
    m_shownRoot = shownRoot;
    if (root == m_monitor.root()) {
        return;
    }
    m_branchMenu->setRoot(root);
    // Not the data of the other repository until the new one is read.
    m_changes->clear();
    m_commits->clear();
    m_branch->setText(QString());
    m_upstream->clear();
    m_lines->clear();
    m_pending->hide();
    m_widget->setCurrentIndex(root.isEmpty() ? 0 : 1);
    m_monitor.setRoot(root);
}

void GitPanel::show(const RepositoryMonitor::Data &data)
{
    const GitStatus::Branch branch = data.status.branch();
    const QString name = branch.shownName();
    QString buttonText = name;
    m_branch->setText(buttonText.replace(QLatin1Char('&'), QLatin1String("&&")));
    m_branch->setToolTip(name.toHtmlEscaped());

    if (branch.name.isEmpty()) {
        m_upstream->clear();
        m_upstream->setToolTip(QString());
    } else if (!branch.upstreamExists) {
        m_upstream->setText(i18nc("@info Git: the branch exists only here", "local"));
        m_upstream->setToolTip(i18nc("@info:tooltip", "The branch is not on a remote repository. Push publishes it."));
    } else {
        // Commits to push and to pull.
        m_upstream->setText(branch.ahead == 0 && branch.behind == 0 ? QStringLiteral("✓") : branch.aheadBehind());
        m_upstream->setToolTip(i18nc("@info:tooltip %1 and %2 are numbers of commits, %3 is a branch",
                                     "%1 to push, %2 to pull, compared with %3 as of the last fetch",
                                     branch.ahead,
                                     branch.behind,
                                     branch.upstream.toHtmlEscaped()));
    }

    m_pending->setText(pendingText(data.pending));
    m_pending->setVisible(data.pending != GitRepository::Pending::None);
    m_changes->setFiles(data.root, data.status.sortedEntries());
    m_commits->setCommits(data.commits);
}

#include "moc_gitpanel.cpp"
