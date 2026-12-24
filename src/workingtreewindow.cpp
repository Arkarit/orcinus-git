/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "workingtreewindow.h"

#include "commitdialog.h"
#include "gitfilelist.h"
#include "gitwindowextension.h"
#include "state.h"

#include <KLocalizedString>

#include <Orcinus/WindowContext>

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QShortcut>
#include <QVBoxLayout>

WorkingTreeWindow::WorkingTreeWindow(const QString &root, const QStringList &folders, Orcinus::WindowContext *context)
    : QDialog(nullptr)
    , m_root(root)
    , m_context(context)
{
    setObjectName(QStringLiteral("gitWorkingTreeWindow"));
    setWindowTitle(i18nc("@title:window %1 is the folder name of a repository", "%1 – Working Tree", QDir(root).dirName()));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("vcs-branch")));
    setWindowFlags(Qt::Window);

    auto *layout = new QVBoxLayout(this);
    auto *top = new QHBoxLayout;
    m_branch = new QLabel;
    m_branch->setObjectName(QStringLiteral("gitWindowBranch"));
    m_branch->setTextFormat(Qt::RichText);
    top->addWidget(m_branch, 1);
    auto *filter = new QLineEdit;
    filter->setObjectName(QStringLiteral("gitFilter"));
    filter->setPlaceholderText(i18nc("@info:placeholder", "Filter…"));
    filter->setClearButtonEnabled(true);
    filter->setMaximumWidth(260);
    top->addWidget(filter);
    layout->addLayout(top);

    m_files = new GitFileList(GitFileList::Form::Full, QStringLiteral("gitWorkingTreeFiles"));
    m_files->setColumnShownByDefault(GitFileModel::ModifiedColumn, true);
    m_files->setCommitOffered(true);
    m_files->setLinesCounted(true); // for the summary
    m_files->setShowInViewOffered(context != nullptr);
    layout->addWidget(m_files, 1);

    const KConfigGroup state = stateGroup(QStringLiteral("Working Tree Window"));
    auto *bottom = new QHBoxLayout;
    auto *options = new QVBoxLayout;
    m_showNew = new QCheckBox;
    m_showNew->setObjectName(QStringLiteral("gitShowNew"));
    m_showNew->setChecked(state.readEntry("ShowNotVersioned", true));
    options->addWidget(m_showNew);
    m_showIgnored = new QCheckBox(i18nc("@option:check", "Show &ignored files"));
    m_showIgnored->setObjectName(QStringLiteral("gitShowIgnored"));
    m_showIgnored->setChecked(state.readEntry("ShowIgnored", false));
    options->addWidget(m_showIgnored);
    m_wholeProject = new QCheckBox(i18nc("@option:check", "Show &whole project"));
    m_wholeProject->setObjectName(QStringLiteral("gitWholeProject"));
    options->addWidget(m_wholeProject);
    bottom->addLayout(options);
    m_summary = new QLabel;
    m_summary->setObjectName(QStringLiteral("gitSummary"));
    m_summary->setAlignment(Qt::AlignRight | Qt::AlignTop);
    m_summary->setWordWrap(true);
    bottom->addWidget(m_summary, 1);
    layout->addLayout(bottom);

    auto *buttons = new QHBoxLayout;
    auto *refresh = new QPushButton(QIcon::fromTheme(QStringLiteral("view-refresh")), i18nc("@action:button", "&Refresh"));
    refresh->setToolTip(i18nc("@info:tooltip", "Read the state of the repository again (F5)"));
    buttons->addWidget(refresh);
    buttons->addStretch();
    m_commit = new QPushButton(QIcon::fromTheme(QStringLiteral("vcs-commit")), i18nc("@action:button", "&Commit…"));
    m_commit->setObjectName(QStringLiteral("gitWindowCommit"));
    buttons->addWidget(m_commit);
    auto *closeButton = new QPushButton(QIcon::fromTheme(QStringLiteral("window-close")), i18nc("@action:button", "Close"));
    buttons->addWidget(closeButton);
    layout->addLayout(buttons);
    for (QPushButton *button : {refresh, m_commit, closeButton}) {
        button->setAutoDefault(false); // Enter belongs to the list and the filter
    }

    connect(filter, &QLineEdit::textChanged, m_files, &GitFileList::setFilter);
    connect(refresh, &QPushButton::clicked, &m_monitor, &RepositoryMonitor::update);
    connect(new QShortcut(QKeySequence(QKeySequence::Refresh), this), &QShortcut::activated, &m_monitor, &RepositoryMonitor::update);
    connect(closeButton, &QPushButton::clicked, this, &QWidget::close);
    connect(m_showNew, &QCheckBox::toggled, this, [this](bool shown) {
        stateGroup(QStringLiteral("Working Tree Window")).writeEntry("ShowNotVersioned", shown);
        showFiles();
    });
    connect(m_showIgnored, &QCheckBox::toggled, this, [this](bool shown) {
        stateGroup(QStringLiteral("Working Tree Window")).writeEntry("ShowIgnored", shown);
        m_monitor.setIgnoredIncluded(shown);
        m_monitor.update();
    });
    connect(m_wholeProject, &QCheckBox::toggled, this, &WorkingTreeWindow::showFiles);
    connect(m_commit, &QPushButton::clicked, this, [this]() {
        CommitDialog::open(m_root, m_context ? m_context->window() : nullptr, m_wholeProject->isChecked() ? QStringList() : m_folders);
    });
    connect(m_files, &GitFileList::commitRequested, this, [this](const QStringList &paths) {
        CommitDialog::open(m_root, m_context ? m_context->window() : nullptr, paths);
    });
    connect(m_files, &GitFileList::showInViewRequested, this, [this](const QString &path) {
        if (m_context) {
            GitWindowExtension::showInView(m_context, m_root, path);
            m_context->window()->activateWindow();
        }
    });
    connect(m_files, &GitFileList::lineCountsChanged, this, &WorkingTreeWindow::updateSummary);
    if (context && context->window()) {
        // Without a parent it can lie behind the main window, but it does not outlive it.
        connect(context->window(), &QObject::destroyed, this, &QWidget::close);
    }

    connect(&m_monitor, &RepositoryMonitor::dataRead, this, &WorkingTreeWindow::showData);
    connect(&m_monitor, &RepositoryMonitor::updated, this, &WorkingTreeWindow::updated);
    m_monitor.setIgnoredIncluded(m_showIgnored->isChecked());
    setFolders(folders);
    updateSummary(); // the texts, before the status is read
    m_monitor.setRoot(root);
    m_monitor.setActive(true);

    resize(state.readEntry("Size", QSize(960, 560)));
    m_files->setFocus();
}

WorkingTreeWindow::~WorkingTreeWindow()
{
    stateGroup(QStringLiteral("Working Tree Window")).writeEntry("Size", size());
}

WorkingTreeWindow *WorkingTreeWindow::open(const QString &root, const QStringList &folders, Orcinus::WindowContext *context)
{
    const QWidgetList widgets = QApplication::topLevelWidgets();
    for (QWidget *widget : widgets) {
        auto *window = qobject_cast<WorkingTreeWindow *>(widget);
        if (window && window->m_root == root && window->m_context == context && window->isVisible()) {
            window->setFolders(folders);
            window->showFiles();
            window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
            window->raise();
            window->activateWindow();
            return window;
        }
    }
    auto *window = new WorkingTreeWindow(root, folders, context);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
    return window;
}

void WorkingTreeWindow::setFolders(const QStringList &folders)
{
    m_folders = folders;
    const QSignalBlocker blocker(m_wholeProject);
    m_wholeProject->setChecked(folders.isEmpty());
    m_wholeProject->setEnabled(!folders.isEmpty());
    m_wholeProject->setToolTip(folders.isEmpty() ? QString()
                                                 : i18nc("@info:tooltip %1 is a list of folders", "Otherwise only: %1", folders.join(QLatin1String(", "))));
}

bool WorkingTreeWindow::isInFolders(const QString &path) const
{
    if (m_wholeProject->isChecked()) {
        return true;
    }
    return std::any_of(m_folders.cbegin(), m_folders.cend(), [&path](const QString &folder) {
        // A folder with only new files is one entry, also when the window is for a folder below it.
        return GitStatus::isBelow(path, folder) || (path.endsWith(QLatin1Char('/')) && folder.startsWith(path));
    });
}

void WorkingTreeWindow::showData(const RepositoryMonitor::Data &data)
{
    const GitStatus::Branch branch = data.status.branch();
    m_branch->setText(
        i18nc("@info %1 is a branch", "Branch: <b>%1</b>", branch.shownName().toHtmlEscaped())
        + (branch.upstreamExists ? QStringLiteral("&nbsp;&nbsp;%1&nbsp;&nbsp;%2").arg(branch.aheadBehind(), branch.upstream.toHtmlEscaped()) : QString()));
    m_entries = data.status.sortedEntries();
    showFiles();
}

void WorkingTreeWindow::showFiles()
{
    QList<GitStatus::Entry> files;
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        if (isInFolders(entry.path) && (m_showNew->isChecked() || !entry.untracked)
            && (m_showIgnored->isChecked() || entry.version != KVersionControlPlugin::IgnoredVersion)) {
            files.append(entry);
        }
    }
    m_files->setFiles(m_root, files);
    updateSummary();
}

void WorkingTreeWindow::updateSummary()
{
    int modified = 0;
    int added = 0;
    int deleted = 0;
    int renamed = 0;
    int conflicts = 0;
    int untracked = 0;
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        if (!isInFolders(entry.path)) {
            continue;
        }
        switch (entry.version) {
        case KVersionControlPlugin::UnversionedVersion:
            ++untracked;
            break;
        case KVersionControlPlugin::AddedVersion:
            ++added;
            break;
        case KVersionControlPlugin::RemovedVersion:
            ++deleted;
            break;
        case KVersionControlPlugin::ConflictingVersion:
            ++conflicts;
            break;
        case KVersionControlPlugin::IgnoredVersion:
            break;
        default:
            ++(entry.originalPath.isEmpty() ? modified : renamed);
        }
    }
    // All of them, so a file that the options hide is not overlooked.
    const GitRepository::LineCount lines = m_files->totalLines();
    m_summary->setText(i18nc("@info:status", "Lines: +%1 −%2", qMax(0, lines.added), qMax(0, lines.removed)) + QLatin1Char('\n')
                       + i18nc("@info:status",
                               "Modified %1, added %2, deleted %3, renamed %4, conflicts %5, untracked %6",
                               modified,
                               added,
                               deleted,
                               renamed,
                               conflicts,
                               untracked));
    m_showNew->setText(i18nc("@option:check %1 is a number of files", "Show &untracked files (%1)", untracked));
}

#include "moc_workingtreewindow.cpp"
