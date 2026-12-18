/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitpanel.h"

#include "branchmenu.h"
#include "gitoperations.h"
#include "newfileactions.h"

#include <KDirWatch>
#include <KFormat>
#include <KLocalizedString>

#include <Orcinus/WindowContext>

#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMimeDatabase>
#include <QScrollBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrent>

namespace
{
constexpr int CommitCount = 20;
constexpr int PathRole = Qt::UserRole;
constexpr int GroupRole = Qt::UserRole + 1;

enum Group {
    Conflicts,
    Changes,
    NotAdded,
};

QString groupTitle(Group group, int count)
{
    switch (group) {
    case Conflicts:
        return i18nc("@title:group Git, with the number of files", "Conflicts (%1)", count);
    case Changes:
        return i18nc("@title:group Git, with the number of files", "Changes (%1)", count);
    case NotAdded:
        return i18nc("@title:group Git, with the number of files", "Not Added (%1)", count);
    }
    return QString();
}

QTreeWidget *createTree(const QString &name)
{
    auto *tree = new QTreeWidget;
    tree->setObjectName(name);
    tree->setColumnCount(1);
    tree->setHeaderHidden(true);
    tree->setUniformRowHeights(true);
    tree->setTextElideMode(Qt::ElideMiddle);
    tree->setFrameShape(QFrame::NoFrame);
    return tree;
}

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
    m_branchMenu = new BranchMenu(page);
    m_branch = new QToolButton;
    m_branch->setObjectName(QStringLiteral("gitBranch"));
    m_branch->setAutoRaise(true);
    m_branch->setIcon(QIcon::fromTheme(QStringLiteral("vcs-branch")));
    m_branch->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_branch->setPopupMode(QToolButton::InstantPopup);
    m_branch->setMenu(m_branchMenu);
    // A long name must not make the panel wide; the tool tip has all of it.
    m_branch->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    header->addWidget(m_branch, 1);
    m_upstream = new QLabel;
    m_upstream->setObjectName(QStringLiteral("gitUpstream"));
    m_upstream->setContentsMargins(4, 0, 4, 0);
    header->addWidget(m_upstream);
    auto *refresh = new QToolButton;
    refresh->setAutoRaise(true);
    refresh->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh")));
    refresh->setToolTip(i18nc("@info:tooltip", "Read the state of the repository again"));
    connect(refresh, &QToolButton::clicked, this, &GitPanel::startUpdate);
    header->addWidget(refresh);
    layout->addLayout(header);

    auto *toolBar = new QToolBar;
    toolBar->setIconSize(QSize(16, 16));
    toolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolBar->addActions(actions);
    layout->addWidget(toolBar);

    m_pending = new QLabel;
    m_pending->setObjectName(QStringLiteral("gitPending"));
    m_pending->setWordWrap(true);
    m_pending->setMargin(6);
    m_pending->hide();
    layout->addWidget(m_pending);

    auto *splitter = new QSplitter(Qt::Vertical);
    m_changes = createTree(QStringLiteral("gitChanges"));
    m_changes->setRootIsDecorated(true);
    m_changes->setColumnCount(2); // the path, and what happened to the file unless it is just changed
    m_changes->header()->setStretchLastSection(false);
    m_changes->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_changes->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_changes->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_changes->setContextMenuPolicy(Qt::CustomContextMenu);
    m_newFileActions = new NewFileActions(this);
    splitter->addWidget(m_changes);
    m_commits = createTree(QStringLiteral("gitCommits"));
    m_commits->setRootIsDecorated(false);
    m_commits->setTextElideMode(Qt::ElideRight);
    splitter->addWidget(m_commits);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    layout->addWidget(splitter, 1);
    m_widget->addWidget(page);

    connect(m_changes, &QTreeWidget::itemActivated, this, &GitPanel::showInView);
    connect(m_changes, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        const QList<QAction *> actions = newFileActions();
        if (!actions.isEmpty()) {
            QMenu::exec(actions, m_changes->viewport()->mapToGlobal(position), nullptr, m_changes);
        }
    });

    m_updateTimer.setSingleShot(true);
    m_updateTimer.setInterval(200);
    connect(&m_updateTimer, &QTimer::timeout, this, &GitPanel::startUpdate);
    connect(&m_reader, &QFutureWatcher<Data>::finished, this, [this]() {
        const Data data = m_reader.result();
        if (m_active && data.root == m_root) {
            show(data);
        }
        if (m_updateAgain) {
            m_updateAgain = false;
            startUpdate();
        } else if (m_active && data.root == m_root) {
            Q_EMIT updated();
        }
    });

    // Changes of files in the working tree: the view that shows them asks for their states, and
    // files elsewhere are usually edited in another application.
    connect(GitOperations::instance(), &GitOperations::repositoryChanged, this, [this](const QString &root) {
        if (root == m_root) {
            scheduleUpdate();
        }
    });
    connect(
        GitOperations::instance(),
        &GitOperations::statusRead,
        this,
        [this](const QString &root) {
            if (root == m_root) {
                scheduleUpdate();
            }
        },
        Qt::QueuedConnection);
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) {
            scheduleUpdate();
        }
    });
}

GitPanel::~GitPanel()
{
    // The reader only uses its own copy of the path, so it may finish on its own.
    m_reader.disconnect(this);
    delete m_widget.data();
}

QWidget *GitPanel::widget()
{
    return m_widget;
}

void GitPanel::activate()
{
    m_active = true;
    startUpdate();
}

void GitPanel::deactivate()
{
    m_active = false;
    m_updateTimer.stop();
    m_watch.reset();
    m_watched.clear();
}

void GitPanel::setRepository(const QString &root, const QString &shownRoot)
{
    m_shownRoot = shownRoot;
    if (root == m_root) {
        return;
    }
    m_root = root;
    m_branchMenu->setRoot(root);
    // Not the data of the other repository until the new one is read.
    m_changes->clear();
    m_commits->clear();
    m_branch->setText(QString());
    m_upstream->clear();
    m_pending->hide();
    m_widget->setCurrentIndex(root.isEmpty() ? 0 : 1);
    startUpdate();
}

void GitPanel::scheduleUpdate()
{
    if (m_active) {
        m_updateTimer.start();
    }
}

GitPanel::Data GitPanel::read(const QString &root)
{
    const GitRepository repository(root);
    return {root, repository.changes(), repository.log(CommitCount), repository.pending(), repository.gitDirectory(), repository.commonDirectory()};
}

void GitPanel::startUpdate()
{
    m_updateTimer.stop();
    if (!m_active) {
        return;
    }
    if (m_root.isEmpty()) {
        m_watch.reset();
        m_watched.clear();
        return;
    }
    if (m_reader.isRunning()) {
        m_updateAgain = true;
        return;
    }
    m_reader.setFuture(QtConcurrent::run(&GitPanel::read, m_root));
}

void GitPanel::watch(const Data &data)
{
    if (m_watched == data.root || data.gitDirectory.isEmpty()) {
        return;
    }
    m_watched = data.root;
    m_watch = std::make_unique<KDirWatch>();
    // HEAD, index, MERGE_HEAD…: git replaces these files, so watch the folder. Our own "git
    // status" does not write the index (GIT_OPTIONAL_LOCKS=0), otherwise this would not end.
    m_watch->addDir(data.gitDirectory);
    if (data.commonDirectory != data.gitDirectory) {
        m_watch->addDir(data.commonDirectory);
    }
    m_watch->addDir(data.commonDirectory + QLatin1String("/refs"), KDirWatch::WatchSubDirs);
    connect(m_watch.get(), &KDirWatch::dirty, this, &GitPanel::scheduleUpdate);
    connect(m_watch.get(), &KDirWatch::created, this, &GitPanel::scheduleUpdate);
    connect(m_watch.get(), &KDirWatch::deleted, this, &GitPanel::scheduleUpdate);
}

void GitPanel::show(const Data &data)
{
    watch(data);

    const GitStatus::Branch branch = data.status.branch();
    const QString name =
        branch.name.isEmpty() ? i18nc("@info Git: HEAD is not on a branch, %1 is a commit", "Detached at %1", branch.commit.left(8)) : branch.name;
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
        m_upstream->setText(branch.ahead == 0 && branch.behind == 0 ? QStringLiteral("✓") : QStringLiteral("↑%1 ↓%2").arg(branch.ahead).arg(branch.behind));
        m_upstream->setToolTip(i18nc("@info:tooltip %1 and %2 are numbers of commits, %3 is a branch",
                                     "%1 to push, %2 to pull, compared with %3 as of the last fetch",
                                     branch.ahead,
                                     branch.behind,
                                     branch.upstream.toHtmlEscaped()));
    }

    m_pending->setText(pendingText(data.pending));
    m_pending->setVisible(data.pending != GitRepository::Pending::None);
    showChanges(data.status);
    showCommits(data.commits);
}

void GitPanel::showChanges(const GitStatus &status)
{
    // Keep what the user closed, selected and scrolled to.
    QSet<int> collapsed;
    for (int i = 0; i < m_changes->topLevelItemCount(); ++i) {
        const QTreeWidgetItem *group = m_changes->topLevelItem(i);
        if (group->childCount() > 0 && !group->isExpanded()) {
            collapsed.insert(group->data(0, GroupRole).toInt());
        }
    }
    const QTreeWidgetItem *current = m_changes->currentItem();
    const QString currentPath = current ? current->data(0, PathRole).toString() : QString();
    const int currentGroup = current ? current->data(0, GroupRole).toInt() : -1;
    const int scrollPosition = m_changes->verticalScrollBar()->value();

    QList<GitStatus::Entry> groups[NotAdded + 1];
    const QList<GitStatus::Entry> entries = status.sortedEntries();
    for (const GitStatus::Entry &entry : entries) {
        if (entry.version == KVersionControlPlugin::ConflictingVersion) {
            groups[Conflicts].append(entry);
        } else {
            groups[entry.untracked ? NotAdded : Changes].append(entry);
        }
    }

    m_changes->clear();
    static const QMimeDatabase mimeDatabase;
    for (int i = Conflicts; i <= NotAdded; ++i) {
        if (groups[i].isEmpty()) {
            continue;
        }
        auto *group = new QTreeWidgetItem(m_changes, {groupTitle(Group(i), int(groups[i].size()))});
        group->setData(0, GroupRole, i);
        QFont font = group->font(0);
        font.setBold(true);
        group->setFont(0, font);
        group->setFirstColumnSpanned(true);
        if (i == NotAdded) {
            group->setToolTip(0, i18nc("@info:tooltip", "Git does not know these files yet. Add them, ignore them, or check them when you commit."));
        }
        for (const GitStatus::Entry &entry : std::as_const(groups[i])) {
            auto *item = new QTreeWidgetItem(group, {entry.path});
            item->setData(0, PathRole, entry.path);
            item->setData(0, GroupRole, i);
            const bool folder = entry.path.endsWith(QLatin1Char('/'));
            item->setIcon(0,
                          folder ? QIcon::fromTheme(QStringLiteral("folder"))
                                 : QIcon::fromTheme(mimeDatabase.mimeTypeForFile(entry.path, QMimeDatabase::MatchExtension).iconName(),
                                                    QIcon::fromTheme(QStringLiteral("unknown"))));
            QString toolTip = entry.path.toHtmlEscaped();
            const QString state = GitStatus::stateText(entry);
            if (i == Changes && !state.isEmpty()) {
                item->setText(1, state);
                item->setForeground(1, m_changes->palette().brush(QPalette::PlaceholderText));
            }
            if (!entry.originalPath.isEmpty()) {
                toolTip = i18nc("@info:tooltip Git: the old and the new name of a file", "%1 → %2", entry.originalPath.toHtmlEscaped(), toolTip);
            } else if (!state.isEmpty()) {
                toolTip = i18nc("@info:tooltip %1 is a file, %2 its state, e.g. deleted", "%1 (%2)", toolTip, state);
            }
            if (entry.version == KVersionControlPlugin::RemovedVersion) {
                font = item->font(0);
                font.setStrikeOut(true);
                item->setFont(0, font);
            }
            item->setToolTip(0, toolTip);
            if (entry.path == currentPath && i == currentGroup) {
                m_changes->setCurrentItem(item);
            }
        }
        group->setExpanded(!collapsed.contains(i));
    }
    if (entries.isEmpty()) {
        auto *item = new QTreeWidgetItem(m_changes, {i18nc("@info Git", "No changes")});
        item->setFlags(Qt::NoItemFlags);
    }
    m_changes->verticalScrollBar()->setValue(scrollPosition);
}

void GitPanel::showCommits(const QList<GitRepository::Commit> &commits)
{
    const int scrollPosition = m_commits->verticalScrollBar()->value();
    m_commits->clear();
    const KFormat format;
    for (const GitRepository::Commit &commit : commits) {
        auto *item = new QTreeWidgetItem(m_commits, {commit.subject});
        const QString refs = commit.refs.isEmpty() ? QString() : QStringLiteral("<br/><b>%1</b>").arg(commit.refs.toHtmlEscaped());
        item->setToolTip(0,
                         QStringLiteral("%1<br/>%2 · %3 · %4%5")
                             .arg(commit.subject.toHtmlEscaped(),
                                  commit.shortHash,
                                  commit.author.toHtmlEscaped(),
                                  format.formatRelativeDateTime(commit.date, QLocale::ShortFormat),
                                  refs));
        if (!commit.refs.isEmpty()) {
            QFont font = item->font(0);
            font.setBold(true);
            item->setFont(0, font);
        }
    }
    m_commits->verticalScrollBar()->setValue(scrollPosition);
}

QList<QAction *> GitPanel::newFileActions() const
{
    QStringList paths;
    const QList<QTreeWidgetItem *> items = m_changes->selectedItems();
    for (const QTreeWidgetItem *item : items) {
        const QString path = item->data(0, PathRole).toString();
        if (!path.isEmpty() && item->data(0, GroupRole).toInt() == NotAdded) {
            paths.append(path);
        }
    }
    return m_newFileActions->actionsFor(m_root, paths);
}

void GitPanel::showInView(const QTreeWidgetItem *item)
{
    QString path = item->data(0, PathRole).toString();
    if (path.isEmpty()) {
        return;
    }
    if (path.endsWith(QLatin1Char('/'))) {
        path.chop(1);
    }
    const QString file = m_shownRoot + QLatin1Char('/') + path;
    // The folder of a deleted file may be gone as well.
    QString folder = QFileInfo(file).path();
    while (folder.size() > m_shownRoot.size() && !QFileInfo::exists(folder)) {
        folder = QFileInfo(folder).path();
    }
    const QUrl folderUrl = QUrl::fromLocalFile(folder);
    if (!m_context->url().matches(folderUrl, QUrl::StripTrailingSlash)) {
        m_context->openUrl(folderUrl);
    }
    if (QFileInfo::exists(file) || QFileInfo(file).isSymLink()) {
        m_context->selectItems({QUrl::fromLocalFile(file)});
    }
}

#include "moc_gitpanel.cpp"
