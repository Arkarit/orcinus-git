/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "commitdialog.h"

#include "commitdraft.h"
#include "commitwidgets.h"
#include "gitsettings.h"
#include "state.h"

#include <KLocalizedString>
#include <KMessageWidget>

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSplitter>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

CommitDialog::CommitDialog(const QString &root, QWidget *mainWindow, const QStringList &paths)
    : QDialog(nullptr)
    , m_draft(CommitDraft::of(root))
    , m_mainWindow(mainWindow)
{
    setObjectName(QStringLiteral("gitCommitWindow"));
    setWindowTitle(i18nc("@title:window %1 is the folder name of a repository", "%1 – Commit", QDir(root).dirName()));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("vcs-commit")));
    setWindowFlags(Qt::Window);

    auto *layout = new QVBoxLayout(this);
    m_controls = new CommitControls(this, true);
    m_controls->setMainWindow(mainWindow);
    auto *top = new QHBoxLayout;
    m_branch = new QLabel;
    m_branch->setObjectName(QStringLiteral("gitCommitBranch"));
    top->addWidget(m_branch, 1);
    m_controls->recent->setText(i18nc("@action:button", "Recent Messages"));
    m_controls->recent->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_controls->suggest->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    top->addWidget(m_controls->suggest);
    top->addWidget(m_controls->recent);
    layout->addLayout(top);

    auto *splitter = new QSplitter(Qt::Vertical);
    splitter->setChildrenCollapsible(false);
    auto *messagePart = new QWidget;
    auto *messageLayout = new QVBoxLayout(messagePart);
    messageLayout->setContentsMargins(0, 0, 0, 0);
    messageLayout->addWidget(m_controls->message, 1);
    auto *messageRow = new QHBoxLayout;
    m_controls->amend->setText(i18nc("@option:check", "&Amend last commit"));
    messageRow->addWidget(m_controls->amend);
    messageRow->addWidget(m_controls->hint, 1);
    messageRow->addStretch();
    messageRow->addWidget(m_controls->length);
    messageLayout->addLayout(messageRow);
    splitter->addWidget(messagePart);

    auto *filesPart = new QWidget;
    auto *filesLayout = new QVBoxLayout(filesPart);
    filesLayout->setContentsMargins(0, 0, 0, 0);
    filesLayout->addWidget(m_controls->lfs);
    // The groups of TortoiseGit, as links.
    const std::pair<const char *, QString> kinds[] = {{"all", i18nc("@action link: check these files", "All")},
                                                      {"none", i18nc("@action link: check these files", "None")},
                                                      {"versioned", i18nc("@action link: check these files", "Versioned")},
                                                      {"new", i18nc("@action link: check these files", "Not versioned")},
                                                      {"added", i18nc("@action link: check these files", "Added")},
                                                      {"deleted", i18nc("@action link: check these files", "Deleted")},
                                                      {"modified", i18nc("@action link: check these files", "Modified")}};
    QString links;
    for (const auto &[kind, text] : kinds) {
        links += QStringLiteral("&nbsp;&nbsp; <a href=\"%1\">%2</a>").arg(QLatin1String(kind), text);
    }
    auto *checkLinks = new QLabel(i18nc("@label followed by links: All, None…", "Check:") + links);
    checkLinks->setObjectName(QStringLiteral("gitCommitCheck"));
    checkLinks->setTextInteractionFlags(Qt::TextBrowserInteraction);
    connect(checkLinks, &QLabel::linkActivated, this, &CommitDialog::check);
    filesLayout->addWidget(checkLinks);

    auto *changesSplitter = new QSplitter(Qt::Horizontal);
    changesSplitter->setChildrenCollapsible(false);
    m_files = new CommitFileList(GitFileList::Form::Full, QStringLiteral("gitCommitFiles"));
    m_files->setColumnShownByDefault(GitFileModel::ExtensionColumn, false); // the list is narrow
    m_files->setShown([this](const GitStatus::Entry &entry) {
        const QStringList chosen = m_draft->chosen();
        const bool isChosen = std::any_of(chosen.cbegin(), chosen.cend(), [&entry](const QString &path) {
            return GitStatus::isBelow(entry.path, path);
        });
        // What may matter for this commit is always there: checked and staged files, conflicts, a merge.
        if (m_showAll || isChosen || entry.staged || entry.version == KVersionControlPlugin::ConflictingVersion
            || m_draft->checkState(entry.path) != Qt::Unchecked || m_draft->data().pending != GitRepository::Pending::None) {
            return true;
        }
        const bool onlyChosen = !chosen.isEmpty() && GitSettings::instance()->commitOnlyChosen();
        return !onlyChosen && (GitSettings::instance()->commitShowsNew() || !entry.untracked);
    });
    changesSplitter->addWidget(m_files);
    m_diff = new CommitDiffView;
    m_diff->setObjectName(QStringLiteral("gitCommitDiff"));
    changesSplitter->addWidget(m_diff);
    changesSplitter->setStretchFactor(0, 1);
    changesSplitter->setStretchFactor(1, 1);
    filesLayout->addWidget(changesSplitter, 1);
    splitter->addWidget(filesPart);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 4);
    layout->addWidget(splitter, 1);

    auto *filesRow = new QHBoxLayout;
    m_showNew = new QCheckBox(i18nc("@option:check", "Show &not versioned files"));
    m_showNew->setObjectName(QStringLiteral("gitCommitShowNew"));
    m_showNew->setChecked(GitSettings::instance()->commitShowsNew());
    filesRow->addWidget(m_showNew);
    m_hidden = new QLabel;
    m_hidden->setObjectName(QStringLiteral("gitCommitHidden"));
    m_hidden->setTextInteractionFlags(Qt::TextBrowserInteraction);
    filesRow->addWidget(m_hidden);
    filesRow->addStretch();
    m_count = new QLabel;
    m_count->setObjectName(QStringLiteral("gitCommitCountLabel"));
    filesRow->addWidget(m_count);
    layout->addLayout(filesRow);
    layout->addWidget(m_controls->news);
    layout->addWidget(m_controls->problem);

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_controls->done, 1);
    buttons->addStretch();
    buttons->addWidget(m_controls->commit);
    auto *closeButton = new QPushButton(QIcon::fromTheme(QStringLiteral("window-close")), i18nc("@action:button", "Close"));
    closeButton->setAutoDefault(false);
    m_controls->commit->setMinimumHeight(closeButton->sizeHint().height());
    buttons->addWidget(closeButton);
    layout->addLayout(buttons);

    connect(closeButton, &QPushButton::clicked, this, &QWidget::close);
    connect(m_showNew, &QCheckBox::toggled, this, [](bool shown) {
        GitSettings::instance()->setCommitShowsNew(shown);
    });
    connect(GitSettings::instance(), &GitSettings::changed, this, [this]() {
        const QSignalBlocker blocker(m_showNew);
        m_showNew->setChecked(GitSettings::instance()->commitShowsNew());
        m_files->showFiles();
    });
    connect(m_hidden, &QLabel::linkActivated, this, [this]() {
        m_showAll = true;
        m_files->showFiles();
    });
    connect(m_files, &GitFileList::currentPathChanged, this, [this]() {
        m_diff->setPath(m_files->currentPath());
    });
    connect(m_files, &CommitFileList::filesShown, this, &CommitDialog::updateLabels);
    connect(m_draft, &CommitDraft::changed, this, &CommitDialog::updateLabels);
    connect(m_controls, &CommitControls::started, this, [this](bool stay) {
        m_closeAfterCommit = !stay;
    });
    connect(m_draft, &CommitDraft::committed, this, [this]() {
        if (std::exchange(m_closeAfterCommit, false)) {
            QDialog::accept();
        }
    });
    if (mainWindow) {
        // Without a parent it can lie behind the main window, but it does not outlive it.
        connect(mainWindow, &QObject::destroyed, this, &QWidget::close);
    }

    // At once, so the window does not open empty.
    m_draft->readNow();
    m_draft->choose(paths);
    m_controls->setDraft(m_draft);
    m_files->setDraft(m_draft);
    m_diff->setDraft(m_draft);
    updateLabels();
    const QModelIndex group = m_files->model()->index(0, 0);
    m_files->setCurrentIndex(m_files->model()->index(0, 0, group));
    m_draft->setWatched(this, true);

    const KConfigGroup state = stateGroup(QStringLiteral("Commit Window"));
    resize(state.readEntry("Size", QSize(1050, 720)));
    m_controls->message->setFocus();
}

CommitDialog::~CommitDialog()
{
    stateGroup(QStringLiteral("Commit Window")).writeEntry("Size", size());
    m_draft->setWatched(this, false);
}

CommitDialog *CommitDialog::open(const QString &root, QWidget *mainWindow, const QStringList &paths)
{
    const QWidgetList widgets = QApplication::topLevelWidgets();
    for (QWidget *widget : widgets) {
        auto *window = qobject_cast<CommitDialog *>(widget);
        if (window && window->m_draft->root() == root && window->isVisible()) {
            window->m_draft->choose(paths);
            window->m_files->showFiles();
            window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
            window->raise();
            window->activateWindow();
            window->m_controls->message->setFocus();
            return window;
        }
    }
    auto *window = new CommitDialog(root, mainWindow, paths);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
    return window;
}

CommitDraft *CommitDialog::draft() const
{
    return m_draft;
}

QString CommitDialog::diffText() const
{
    return m_diff->toPlainText();
}

void CommitDialog::setCurrentPath(const QString &path)
{
    m_files->setCurrentPath(path);
}

void CommitDialog::updateLabels()
{
    const QString branch = m_draft->data().status.branch().name;
    m_branch->setText(branch.isEmpty() ? i18nc("@label", "Not on a branch (detached HEAD)")
                                       : i18nc("@label %1 is a branch name", "Commit to: <b>%1</b>", branch.toHtmlEscaped()));
    m_count->setText(i18nc("@info:status", "%1 files chosen, %2 in total", int(m_draft->checkedPaths().size()), int(m_draft->entries().size())));
    const int hidden = m_files->hiddenCount();
    m_hidden->setVisible(hidden > 0);
    m_hidden->setText(i18ncp("@info", "%1 more file is not shown.", "%1 more files are not shown.", hidden)
                      + QStringLiteral(" <a href=\"all\">%1</a>").arg(i18nc("@action link: show the files that are hidden", "Show all")));
}

void CommitDialog::check(const QString &kind)
{
    const QList<GitStatus::Entry> entries = m_draft->entries();
    for (const GitStatus::Entry &entry : entries) {
        const bool conflict = entry.version == KVersionControlPlugin::ConflictingVersion;
        const bool added = entry.version == KVersionControlPlugin::AddedVersion;
        const bool deleted = entry.version == KVersionControlPlugin::RemovedVersion;
        // Not those the user does not see, and no conflicts: checking them says that they are resolved.
        if (!m_files->files()->indexOf(entry.path).isValid() || (conflict && kind != QLatin1String("none"))) {
            continue;
        }
        const bool checked = kind == QLatin1String("all") || (kind == QLatin1String("versioned") && !entry.untracked)
            || (kind == QLatin1String("new") && entry.untracked) || (kind == QLatin1String("added") && added) || (kind == QLatin1String("deleted") && deleted)
            || (kind == QLatin1String("modified") && !entry.untracked && !added && !deleted);
        m_draft->setCheckState(entry.path, checked ? Qt::Checked : Qt::Unchecked);
    }
}

void CommitDialog::accept()
{
    if (m_draft->canCommit()) {
        m_closeAfterCommit = true;
        m_draft->commit();
    }
}

void CommitDialog::reject()
{
    // The result of a running commit is shown here.
    if (!m_draft->isCommitting()) {
        QDialog::reject();
    }
}

#include "moc_commitdialog.cpp"
