/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitpanel.h"

#include "branchmenu.h"
#include "commitdraft.h"
#include "commitlist.h"
#include "commitwidgets.h"
#include "gitoperations.h"
#include "gitpush.h"
#include "gitsettings.h"
#include "gitwindowextension.h"
#include "mergedialog.h"
#include "panelsection.h"
#include "workingtreewindow.h"

#include <KLocalizedString>
#include <KMessageWidget>

#include <Orcinus/WindowContext>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QSplitter>
#include <QStackedWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
/// How long the result of an operation stays in the panel.
constexpr auto DoneShownFor = std::chrono::seconds(4);
/// How long the view may take to select what the panel asked for, e.g. in folders not listed yet.
constexpr auto RequestTime = std::chrono::seconds(3);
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

    // ---- branch and buttons
    auto *head = new QWidget;
    auto *headLayout = new QVBoxLayout(head);
    headLayout->setContentsMargins(0, 0, 0, 0);
    headLayout->setSpacing(0);
    auto *header = new QHBoxLayout;
    header->setContentsMargins(4, 4, 4, 2);
    m_branchMenu = new BranchMenu(head);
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
    m_link = new QToolButton;
    m_link->setObjectName(QStringLiteral("gitLink"));
    m_link->setAutoRaise(true);
    m_link->setCheckable(true);
    m_link->setIcon(QIcon::fromTheme(QStringLiteral("link")));
    m_link->setToolTip(i18nc("@info:tooltip", "Link with the file view: files selected here are also selected there, and the other way round"));
    connect(m_link, &QToolButton::clicked, this, [](bool checked) {
        GitSettings::instance()->setFilesLinked(checked);
    });
    header->addWidget(m_link);
    auto *refresh = new QToolButton;
    refresh->setAutoRaise(true);
    refresh->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh")));
    refresh->setToolTip(i18nc("@info:tooltip", "Read the state of the repository again"));
    connect(refresh, &QToolButton::clicked, this, [this]() {
        if (m_draft) {
            m_draft->update();
        }
    });
    header->addWidget(refresh);
    auto *overview = new QToolButton;
    overview->setObjectName(QStringLiteral("gitOverview"));
    overview->setAutoRaise(true);
    overview->setIcon(QIcon::fromTheme(QStringLiteral("window-new")));
    overview->setToolTip(i18nc("@info:tooltip", "Check for Modifications: show the changes in a window of their own"));
    connect(overview, &QToolButton::clicked, this, [this]() {
        if (m_draft) {
            WorkingTreeWindow::open(m_draft->root(), {}, m_context);
        }
    });
    header->addWidget(overview);
    headLayout->addLayout(header);

    // With text: these are what the panel is there for. What does not fit moves to a menu.
    auto *toolBar = new QToolBar;
    toolBar->setIconSize(QSize(16, 16));
    toolBar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolBar->addActions(actions);
    headLayout->addWidget(toolBar);

    // Push, pull and the like answer here, where they were started.
    m_done = new KMessageWidget;
    m_done->setObjectName(QStringLiteral("gitDone"));
    m_done->setMessageType(KMessageWidget::Positive);
    m_done->setWordWrap(true);
    m_done->setCloseButtonVisible(true);
    m_done->hide();
    headLayout->addWidget(m_done);
    m_doneTimer.setSingleShot(true);
    m_doneTimer.setInterval(DoneShownFor);
    connect(&m_doneTimer, &QTimer::timeout, m_done, &KMessageWidget::animatedHide);
    connect(GitOperations::instance(), &GitOperations::jobSucceeded, this, [this](const QString &root, const QString &message) {
        if (message.isEmpty() || root != this->root()) {
            return;
        }
        m_done->setText(message);
        if (!m_done->isVisible() || m_done->isHideAnimationRunning()) {
            m_done->animatedShow();
        }
        m_doneTimer.start();
    });

    m_pending = new KMessageWidget;
    m_pending->setObjectName(QStringLiteral("gitPending"));
    m_pending->setMessageType(KMessageWidget::Warning);
    m_pending->setWordWrap(true);
    m_pending->setCloseButtonVisible(false);
    m_pending->hide();
    m_abortPending = new QAction(QIcon::fromTheme(QStringLiteral("dialog-cancel")), i18nc("@action:button", "Abort Merge"), m_pending);
    m_abortPending->setObjectName(QStringLiteral("gitAbortPending"));
    connect(m_abortPending, &QAction::triggered, this, [this]() {
        MergeDialog::abortPending(root(), m_widget->window());
    });
    m_pending->addAction(m_abortPending);
    headLayout->addWidget(m_pending);
    m_missing = new QLabel;
    m_missing->setObjectName(QStringLiteral("gitMissingLfs"));
    m_missing->setWordWrap(true);
    m_missing->setMargin(6);
    m_missing->setTextInteractionFlags(Qt::TextBrowserInteraction);
    m_missing->setToolTip(i18nc("@info:tooltip", "In the folder there are only small text files (pointers) instead of the content."));
    m_missing->hide();
    connect(m_missing, &QLabel::linkActivated, this, [this]() {
        if (m_draft) {
            startLfsDownload(m_draft->root(), m_context->window());
        }
    });
    headLayout->addWidget(m_missing);

    // ---- files
    m_changes = new CommitFileList(GitFileList::Form::Compact, QStringLiteral("gitChanges"));
    m_changes->setFrameShape(QFrame::NoFrame);
    m_changes->setCommitOffered(true);
    m_changes->setShowInViewOffered(true);
    m_changes->setLinesCounted(true);
    m_changes->setMinimumHeight(90);

    m_filesPart = new QWidget;
    auto *filesLayout = new QVBoxLayout(m_filesPart);
    filesLayout->setContentsMargins(0, 0, 0, 0);
    filesLayout->setSpacing(0);
    auto *checkLinks = m_changes->createCheckLinks(m_filesPart);
    checkLinks->setContentsMargins(6, 2, 6, 2);
    filesLayout->addWidget(checkLinks);
    filesLayout->addWidget(m_changes, 1);

    // ---- diff
    m_diff = new CommitDiffView;
    m_diff->setObjectName(QStringLiteral("gitPanelDiff"));
    m_diff->setFrameShape(QFrame::NoFrame);
    m_diff->setMinimumHeight(70);
    m_diffSection = new PanelSection(QStringLiteral("gitDiffToggle"), i18nc("@action:button shows or hides a part of the panel", "Diff"), m_diff, 220, false);

    // ---- commit
    m_controls = new CommitControls(m_widget, false);
    m_controls->setMainWindow(context->window());
    m_controls->message->setMinimumHeight(50);
    auto *commitPart = new QWidget;
    auto *commitLayout = new QVBoxLayout(commitPart);
    commitLayout->setContentsMargins(6, 6, 6, 6);
    commitLayout->addWidget(m_controls->news);
    commitLayout->addLayout(m_controls->messageActions());
    commitLayout->addWidget(m_controls->message, 1);
    commitLayout->addWidget(m_controls->hint);
    commitLayout->addWidget(m_controls->lfs);
    commitLayout->addWidget(m_controls->problem);
    auto *commitRow = new QHBoxLayout;
    commitRow->addWidget(m_controls->amend);
    commitRow->addStretch();
    commitRow->addWidget(m_controls->length);
    commitRow->addWidget(m_controls->commit);
    commitLayout->addLayout(commitRow);
    commitLayout->addWidget(m_controls->done);
    m_commitSection =
        new PanelSection(QStringLiteral("gitCommitToggle"), i18nc("@action:button shows or hides a part of the panel", "Commit"), commitPart, 190, true);

    // ---- last commits
    m_commits = new CommitList;
    m_commits->setObjectName(QStringLiteral("gitCommits"));
    m_commits->setFrameShape(QFrame::NoFrame);
    m_commits->setMinimumHeight(60);
    m_commitsSection =
        new PanelSection(QStringLiteral("gitCommitsToggle"), i18nc("@action:button shows or hides a part of the panel", "Last Commits"), m_commits, 180, false);

    // Narrow: all below each other. Wide: the files and the diff next to the rest, see arrange().
    m_parts = new QSplitter(Qt::Vertical);
    m_parts->setChildrenCollapsible(false);
    m_filler = new QWidget;
    for (QWidget *part :
         {m_filesPart, static_cast<QWidget *>(m_diffSection), static_cast<QWidget *>(m_commitSection), static_cast<QWidget *>(m_commitsSection), m_filler}) {
        m_parts->addWidget(part);
    }
    m_parts->setStretchFactor(0, 1); // the files get the room that is left
    connect(m_parts, &QSplitter::splitterMoved, this, [this]() {
        for (PanelSection *section : {m_diffSection, m_commitSection, m_commitsSection}) {
            section->rememberHeight();
        }
    });
    // If it is too low for all open parts, they are not squeezed.
    auto *scrollArea = new QScrollArea;
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrollArea->setWidgetResizable(true);
    scrollArea->setWidget(m_parts);
    m_columns = new QSplitter(Qt::Horizontal);
    m_columns->setChildrenCollapsible(false);
    m_columns->addWidget(scrollArea);
    auto *repository = new QWidget;
    auto *repositoryLayout = new QVBoxLayout(repository);
    repositoryLayout->setContentsMargins(0, 0, 0, 0);
    repositoryLayout->setSpacing(0);
    repositoryLayout->addWidget(head);
    repositoryLayout->addWidget(m_columns, 1);
    m_widget->addWidget(repository);
    m_columns->installEventFilter(this);
    // Files that change while Orcinus stays active, e.g. by its AI agent or in a folder the view
    // does not show, are noticed by nothing else: read the state again when the user turns here.
    m_widget->installEventFilter(this);
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *old, QWidget *now) {
        if (now && m_widget->isAncestorOf(now) && !(old && m_widget->isAncestorOf(old))) {
            readAgain();
        }
    });
    for (PanelSection *section : {m_diffSection, m_commitSection, m_commitsSection}) {
        connect(section, &PanelSection::toggled, this, &GitPanel::updateFiller);
    }
    updateFiller();

    connect(m_commitsSection, &PanelSection::toggled, this, [](bool shown) {
        GitSettings::instance()->setCommitsShown(shown);
    });
    connect(GitSettings::instance(), &GitSettings::changed, this, &GitPanel::readSettings);
    readSettings();
    connect(m_changes, &GitFileList::showInViewRequested, this, [this](const QString &path) {
        GitWindowExtension::showInView(m_context, m_shownRoot, path);
    });
    // Not for every file while the user goes through the list with the keyboard.
    m_linkTimer.setSingleShot(true);
    m_linkTimer.setInterval(150);
    connect(&m_linkTimer, &QTimer::timeout, this, &GitPanel::linkToView);
    connect(m_changes, &GitFileList::selectedPathsChanged, this, [this]() {
        if (!m_linking) {
            m_linkTimer.start();
        }
    });
    connect(m_context, &Orcinus::WindowContext::selectionChanged, this, &GitPanel::linkFromView);
    connect(m_changes, &GitFileList::commitRequested, this, &GitPanel::startCommit);
    connect(m_changes, &GitFileList::lineCountsChanged, this, &GitPanel::updateNotes);
    connect(m_changes, &GitFileList::currentPathChanged, this, [this]() {
        m_diff->setPath(m_changes->currentPath());
        updateNotes();
    });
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
    m_active = true;
    if (m_draft) {
        m_draft->setWatched(this, true);
    }
}

void GitPanel::deactivate()
{
    m_active = false;
    if (m_draft) {
        m_draft->setWatched(this, false);
    }
}

QString GitPanel::root() const
{
    return m_draft ? m_draft->root() : QString();
}

void GitPanel::startCommit(const QStringList &paths)
{
    if (!m_draft) {
        return;
    }
    m_draft->choose(paths);
    m_commitSection->setOpen(true);
    m_widget->window()->activateWindow();
    m_controls->message->setFocus();
}

void GitPanel::linkToView()
{
    const GitSettings::LinkFiles link = GitSettings::instance()->linkFiles();
    if (link == GitSettings::LinkFiles::No || !m_active || !m_draft) {
        return;
    }
    // The current file decides about the folder.
    QStringList paths = m_changes->selectedPaths();
    if (const qsizetype current = paths.indexOf(m_changes->currentPath()); current > 0) {
        paths.move(current, 0);
    }
    QList<QUrl> urls;
    for (const QString &path : std::as_const(paths)) {
        const QFileInfo file(QDir::cleanPath(m_shownRoot + QLatin1Char('/') + path));
        if (file.exists() || file.isSymLink()) { // not deleted
            urls.append(QUrl::fromLocalFile(file.filePath()));
        }
    }
    const QList<QUrl> selected = m_context->selectedItems();
    const QSet<QUrl> requested(urls.cbegin(), urls.cend());
    if (urls.isEmpty() || requested == QSet<QUrl>(selected.cbegin(), selected.cend())) {
        return;
    }
    m_requested = requested;
    m_requestDeadline.setRemainingTime(RequestTime);
    if (link != GitSettings::LinkFiles::Folder) {
        // The view may be in a subfolder, e.g. after "Go to Folder": it goes back to the top of
        // the repository, so that expanding works there instead of going from folder to folder.
        const QUrl top = QUrl::fromLocalFile(m_shownRoot);
        if (!m_context->url().adjusted(QUrl::StripTrailingSlash).isParentOf(urls.constFirst())) {
            m_context->openUrl(top);
        }
        m_context->revealItems(urls,
                               link == GitSettings::LinkFiles::Expand ? Orcinus::WindowContext::Reveal::Expand
                                                                      : Orcinus::WindowContext::Reveal::ExpandAndCollapse);
        return;
    }
    const auto folderOf = [](const QUrl &url) {
        return url.adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash);
    };
    const QUrl folder = folderOf(urls.constFirst());
    urls.removeIf([&](const QUrl &url) {
        return folderOf(url) != folder;
    });
    if (!m_context->url().matches(folder, QUrl::StripTrailingSlash)) {
        m_context->openUrl(folder);
    }
    m_context->selectItems(urls);
}

void GitPanel::linkFromView(const QList<QUrl> &selection)
{
    // The view also reports the same selection again, e.g. when a folder is expanded.
    const QSet<QUrl> selected(selection.cbegin(), selection.cend());
    if (selected == std::exchange(m_viewSelection, selected) || selected.isEmpty()) {
        return;
    }
    if (!m_requested.isEmpty()) {
        // The answer to linkToView(); it may leave out files, which stay selected here.
        if (m_requested.contains(selected)) {
            m_requested.clear();
            return;
        }
        // On the way to it, e.g. the folder the view comes from, or while folders are expanded.
        if (!m_requestDeadline.hasExpired()) {
            return;
        }
        m_requested.clear();
    }
    if (GitSettings::instance()->linkFiles() == GitSettings::LinkFiles::No || !m_active || !m_draft) {
        return;
    }
    const QString prefix = m_shownRoot + QLatin1Char('/');
    const QStringList listed = m_changes->files()->paths();
    QStringList paths;
    for (const QUrl &url : selection) {
        const QString file = url.toLocalFile();
        if (file.startsWith(prefix) && listed.contains(file.mid(prefix.size()))) {
            paths.append(file.mid(prefix.size()));
        }
    }
    if (paths.isEmpty()) {
        return;
    }
    m_linkTimer.stop();
    m_linking = true;
    m_changes->setCurrentPath(paths.constFirst());
    m_changes->setSelectedPaths(paths);
    m_linking = false;
}

void GitPanel::readSettings()
{
    m_link->setChecked(GitSettings::instance()->linkFiles() != GitSettings::LinkFiles::No);
    m_commitsSection->setOpen(GitSettings::instance()->commitsShown());
}

bool GitPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_widget && event->type() == QEvent::Enter) {
        readAgain();
    }
    if (watched == m_columns && event->type() == QEvent::Resize) {
        // Not at once: the splitter is in the middle of its layout.
        QTimer::singleShot(0, this, &GitPanel::arrange);
    }
    return Orcinus::Panel::eventFilter(watched, event);
}

void GitPanel::readAgain()
{
    if (m_draft && m_active) {
        m_draft->update();
    }
}

void GitPanel::arrange()
{
    // Some distance between the two, so dragging the border does not flicker.
    const int width = m_columns->width();
    const bool wide = width >= (m_wide ? 760 : 800);
    if (wide == m_wide && m_arranged) {
        return;
    }
    const bool first = !std::exchange(m_arranged, true);
    m_wide = wide;
    if (wide) {
        m_columns->insertWidget(0, m_filesPart);
        m_columns->insertWidget(1, m_diffSection);
        m_columns->setSizes({(width - 330) * 2 / 5, (width - 330) * 3 / 5, 330});
        m_columns->setStretchFactor(0, 2);
        m_columns->setStretchFactor(1, 3);
        m_columns->setStretchFactor(2, 0);
    } else if (!first) {
        m_parts->insertWidget(0, m_filesPart);
        m_parts->insertWidget(1, m_diffSection);
        m_parts->setStretchFactor(0, 1);
    }
    updateFiller();
    for (PanelSection *section : {m_diffSection, m_commitSection, m_commitsSection}) {
        section->restoreHeight();
    }
}

void GitPanel::updateFiller()
{
    // Something has to take the height when both sections in the commit column are collapsed.
    m_filler->setVisible(m_wide && !m_commitSection->isOpen() && !m_commitsSection->isOpen());
    // A border can only be dragged if an open section is below it.
    bool openBelow = false;
    for (int i = m_parts->count() - 1; i > 0; --i) {
        const auto *section = qobject_cast<PanelSection *>(m_parts->widget(i));
        openBelow = openBelow || (section && section->isOpen());
        m_parts->handle(i)->setEnabled(openBelow);
        m_parts->handle(i)->setCursor(openBelow ? Qt::SplitVCursor : Qt::ArrowCursor);
    }
}

void GitPanel::updateMissing()
{
    const int count = m_draft ? m_draft->data().missingLfsFiles : 0;
    m_missing->setVisible(count > 0);
    QString text = i18ncp("@info", "%1 file of Git LFS is not downloaded.", "%1 files of Git LFS are not downloaded.", count);
    if (m_draft && !GitOperations::instance()->isRunning(m_draft->root())) {
        text += QStringLiteral(" <a href=\"download\">%1</a>").arg(i18nc("@action link: the content of files", "Download"));
    }
    m_missing->setText(text);
}

void GitPanel::updateNotes()
{
    m_diffSection->setNote(m_changes->currentPath().section(QLatin1Char('/'), -1));
    if (!m_draft || m_draft->entries().isEmpty()) {
        m_commitSection->setNote(QString());
        return;
    }
    QString note = i18nc("@info:status", "%1 of %2 files", int(m_draft->checkedPaths().size()), int(m_draft->entries().size()));
    const GitRepository::LineCount lines = m_changes->totalLines();
    if (lines.added + lines.removed > 0) {
        note += QStringLiteral(", +%1 −%2").arg(lines.added).arg(lines.removed);
    }
    m_commitSection->setNote(note);
}

void GitPanel::setRepository(const QString &root, const QString &shownRoot)
{
    m_shownRoot = shownRoot;
    if (root == this->root()) {
        return;
    }
    if (m_draft) {
        m_draft->setWatched(this, false);
        m_draft->disconnect(this);
    }
    m_branchMenu->setRoot(root);
    // Not the data of the other repository until the new one is read.
    m_commits->clear();
    m_branch->setText(QString());
    m_upstream->clear();
    m_doneTimer.stop();
    m_done->hide();
    m_pending->hide();
    m_widget->setCurrentIndex(root.isEmpty() ? 0 : 1);
    m_draft = root.isEmpty() ? nullptr : CommitDraft::of(root);
    m_changes->setDraft(m_draft);
    m_diff->setDraft(m_draft);
    m_controls->setDraft(m_draft);
    if (m_draft) {
        connect(m_draft, &CommitDraft::filesRead, this, [this]() {
            show(m_draft->data());
        });
        connect(m_draft, &CommitDraft::changed, this, &GitPanel::updateNotes);
        connect(m_draft, &CommitDraft::changed, this, &GitPanel::updateMissing);
        connect(m_draft, &CommitDraft::updated, this, &GitPanel::updated);
        m_draft->setWatched(this, m_active);
    }
    updateMissing();
    updateNotes();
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

    QString pending = pendingText(data.pending);
    if (data.pending == GitRepository::Pending::Merge) {
        const QString merging = GitRepository(root()).mergingBranch();
        if (!merging.isEmpty() && !branch.name.isEmpty()) {
            pending = i18nc("@info %1 and %2 are branches", "Merging %1 into %2. Resolve the conflicts, then commit.", merging, branch.name);
        }
    }
    m_pending->setText(pending);
    m_pending->setVisible(data.pending != GitRepository::Pending::None);
    m_abortPending->setVisible(data.pending != GitRepository::Pending::None && data.pending != GitRepository::Pending::Rebase);
    m_abortPending->setText(data.pending == GitRepository::Pending::Merge ? i18nc("@action:button", "Abort Merge") : i18nc("@action:button", "Abort"));
    m_commits->setCommits(data.commits);
}

#include "moc_gitpanel.cpp"
