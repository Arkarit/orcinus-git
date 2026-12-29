/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "logwindow.h"

#include "commitlist.h"
#include "commitwidgets.h"
#include "diffhighlighter.h"
#include "diffviewer.h"
#include "gitoperations.h"
#include "refdialogs.h"
#include "state.h"

#include <KLocalizedString>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDir>
#include <QFileDialog>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>

namespace
{
constexpr int PageSize = 500;
constexpr int IndexRole = Qt::UserRole + 1; ///< of the commit in m_all, or of the file in m_shownFiles

enum CommitColumn {
    SubjectColumn,
    AuthorColumn,
    DateColumn,
    HashColumn,
};

bool matches(const GitRepository::Commit &commit, const QString &filter)
{
    return commit.subject.contains(filter, Qt::CaseInsensitive) || commit.author.contains(filter, Qt::CaseInsensitive)
        || commit.hash.startsWith(filter, Qt::CaseInsensitive);
}
}

LogWindow::LogWindow(const QString &root, const QStringList &paths, QWidget *mainWindow)
    : QDialog(nullptr)
    , m_root(root)
    , m_paths(paths)
    , m_mainWindow(mainWindow)
{
    setObjectName(QStringLiteral("gitLogWindow"));
    const QString name = QDir(root).dirName();
    setWindowTitle(
        paths.isEmpty() || (paths.size() == 1 && paths.constFirst().isEmpty())
            ? i18nc("@title:window %1 is the folder name of a repository", "%1 – Log", name)
            : i18nc("@title:window %1 is the folder name of a repository, %2 files or folders", "%1 – Log of %2", name, paths.join(QLatin1String(", "))));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("view-history")));
    setWindowFlags(Qt::Window);

    auto *layout = new QVBoxLayout(this);
    auto *top = new QHBoxLayout;
    m_filter = new QLineEdit;
    m_filter->setObjectName(QStringLiteral("gitLogFilter"));
    m_filter->setPlaceholderText(i18nc("@info:placeholder", "Filter by message, author or hash…"));
    m_filter->setClearButtonEnabled(true);
    top->addWidget(m_filter, 1);
    m_allBranches = new QCheckBox(i18nc("@option:check", "&All branches"));
    m_allBranches->setObjectName(QStringLiteral("gitLogAllBranches"));
    m_allBranches->setToolTip(i18nc("@info:tooltip", "Also the commits of the other branches, of the remote branches and of the tags"));
    m_allBranches->setChecked(stateGroup(QStringLiteral("Log Window")).readEntry("AllBranches", false));
    top->addWidget(m_allBranches);
    layout->addLayout(top);

    auto *splitter = new QSplitter(Qt::Vertical);
    splitter->setChildrenCollapsible(false);
    m_commits = new QTreeWidget;
    m_commits->setObjectName(QStringLiteral("gitLogCommits"));
    m_commits->setColumnCount(4);
    m_commits->setHeaderLabels(
        {i18nc("@title:column", "Message"), i18nc("@title:column", "Author"), i18nc("@title:column", "Date"), i18nc("@title:column commit hash", "Commit")});
    m_commits->setRootIsDecorated(false);
    m_commits->setUniformRowHeights(true);
    m_commits->setAllColumnsShowFocus(true);
    m_commits->setContextMenuPolicy(Qt::CustomContextMenu);
    m_commits->setItemDelegateForColumn(SubjectColumn, CommitList::subjectDelegate(m_commits));
    m_commits->header()->setStretchLastSection(false);
    m_commits->header()->setSectionResizeMode(SubjectColumn, QHeaderView::Stretch);
    m_commits->header()->setSectionResizeMode(AuthorColumn, QHeaderView::Interactive);
    m_commits->header()->setSectionResizeMode(DateColumn, QHeaderView::ResizeToContents);
    m_commits->header()->setSectionResizeMode(HashColumn, QHeaderView::ResizeToContents);
    m_commits->setColumnWidth(AuthorColumn, fontMetrics().averageCharWidth() * 20);
    splitter->addWidget(m_commits);

    m_message = new QPlainTextEdit;
    m_message->setObjectName(QStringLiteral("gitLogMessage"));
    m_message->setReadOnly(true);
    m_message->setPlaceholderText(i18nc("@info:placeholder", "Choose a commit to see its message."));
    splitter->addWidget(m_message);

    m_files = new QTreeWidget;
    m_files->setObjectName(QStringLiteral("gitLogFiles"));
    m_files->setColumnCount(2);
    m_files->setHeaderLabels({i18nc("@title:column", "Path"), i18nc("@title:column", "Status")});
    m_files->setRootIsDecorated(false);
    m_files->setUniformRowHeights(true);
    m_files->setContextMenuPolicy(Qt::CustomContextMenu);
    m_files->header()->setStretchLastSection(false);
    m_files->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_files->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_files->setTextElideMode(Qt::ElideMiddle);
    m_diff = new CommitDiffView;
    m_diff->setObjectName(QStringLiteral("gitLogDiff"));
    auto *changes = new QSplitter(Qt::Horizontal);
    changes->setChildrenCollapsible(false);
    changes->addWidget(m_files);
    changes->addWidget(m_diff);
    changes->setStretchFactor(0, 2);
    changes->setStretchFactor(1, 3);
    changes->setSizes({400, 600});
    splitter->addWidget(changes);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);
    splitter->setStretchFactor(2, 3);
    splitter->setSizes({270, 110, 270});
    layout->addWidget(splitter, 1);

    auto *bottom = new QHBoxLayout;
    m_count = new QLabel;
    m_count->setObjectName(QStringLiteral("gitLogCount"));
    bottom->addWidget(m_count, 1);
    auto *close = new QPushButton(QIcon::fromTheme(QStringLiteral("window-close")), i18nc("@action:button", "Close"));
    close->setAutoDefault(false);
    bottom->addWidget(close);
    layout->addLayout(bottom);

    connect(close, &QPushButton::clicked, this, &QWidget::close);
    m_filterTimer.setSingleShot(true);
    m_filterTimer.setInterval(250);
    connect(m_filter, &QLineEdit::textChanged, &m_filterTimer, qOverload<>(&QTimer::start));
    connect(&m_filterTimer, &QTimer::timeout, this, &LogWindow::applyFilter);
    connect(m_allBranches, &QCheckBox::toggled, this, [this](bool all) {
        stateGroup(QStringLiteral("Log Window")).writeEntry("AllBranches", all);
        reload();
    });
    connect(m_commits->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        if (value >= m_commits->verticalScrollBar()->maximum() - m_commits->verticalScrollBar()->pageStep()) {
            readMore();
        }
    });
    connect(m_commits, &QTreeWidget::currentItemChanged, this, &LogWindow::showDetails);
    connect(m_commits, &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        QTreeWidgetItem *item = m_commits->itemAt(position);
        if (!item) {
            return;
        }
        QMenu menu(this);
        fillCommitMenu(&menu, item);
        menu.exec(m_commits->viewport()->mapToGlobal(position));
    });
    connect(m_files, &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        QTreeWidgetItem *item = m_files->itemAt(position);
        if (!item) {
            return;
        }
        QMenu menu(this);
        fillFileMenu(&menu, item);
        menu.exec(m_files->viewport()->mapToGlobal(position));
    });
    connect(m_files, &QTreeWidget::currentItemChanged, this, &LogWindow::showDiff);
    // Not itemActivated(): with "single click opens files" each click would start the diff program.
    connect(m_files, &QTreeWidget::itemDoubleClicked, this, &LogWindow::compareCurrentFile);
    for (const int key : {Qt::Key_Return, Qt::Key_Enter}) {
        connect(new QShortcut(QKeySequence(key), m_files, nullptr, nullptr, Qt::WidgetShortcut), &QShortcut::activated, this, &LogWindow::compareCurrentFile);
    }
    connect(&m_reader, &QFutureWatcher<QList<GitRepository::Commit>>::finished, this, [this]() {
        if (std::exchange(m_readAgain, false)) {
            reload();
            return;
        }
        const QList<GitRepository::Commit> commits = m_reader.result();
        m_complete = m_reader.property("all").toBool() || commits.size() < PageSize;
        m_all += commits;
        showCommits();
        // A filter needs all of them; a window higher than the first commits reads on.
        if (!m_complete && (!m_filter->text().trimmed().isEmpty() || m_commits->verticalScrollBar()->maximum() == 0)) {
            readMore();
        }
    });
    connect(&m_detailsReader, &QFutureWatcher<GitRepository::CommitDetails>::finished, this, [this]() {
        const GitRepository::Commit *current = commitOf(m_commits->currentItem());
        const QString readHash = m_detailsReader.property("hash").toString();
        if (!current || current->hash != readHash) {
            showDetails(); // another one meanwhile
            return;
        }
        const GitRepository::CommitDetails details = m_detailsReader.result();
        const auto when = [](const QDateTime &date) {
            const QLocale locale;
            const QDateTime local = date.toLocalTime();
            return locale.toString(local.date(), QLocale::LongFormat) + QLatin1Char(' ') + locale.toString(local.time(), QLocale::ShortFormat);
        };
        QString text = details.message;
        text += QStringLiteral("\n\n")
            + i18nc("@info %1 is a name, %2 an email address, %3 a date", "Author: %1 <%2>, %3", current->author, details.authorEmail, when(current->date));
        if (details.committer != current->author) {
            text += QLatin1Char('\n') + i18nc("@info %1 is a name, %2 a date", "Committed by: %1, %2", details.committer, when(details.committed));
        }
        text += QLatin1Char('\n') + i18nc("@info %1 is a commit hash", "Commit: %1", current->hash);
        if (current->parents.size() > 1) {
            text += QLatin1Char('\n') + i18nc("@info %1 is a list of commit hashes", "Merge of: %1", current->parents.join(QLatin1String(", ")));
        }
        m_message->setPlainText(text);
        m_shownHash = current->hash;
        m_shownFiles = details.files;
        // The diff changes once, below.
        const QSignalBlocker blocker(m_files);
        m_files->clear();
        for (qsizetype i = 0; i < m_shownFiles.size(); ++i) {
            const GitStatus::Entry &entry = m_shownFiles.at(i);
            auto *item = new QTreeWidgetItem(m_files, {entry.path, GitStatus::stateText(entry)});
            item->setData(0, IndexRole, int(i));
            if (!entry.originalPath.isEmpty()) {
                item->setToolTip(0, i18nc("@info:tooltip %1 is the old path", "Renamed from %1", entry.originalPath));
            }
        }
        // In the log of a file or folder its own changes first.
        const auto own = std::find_if(m_shownFiles.cbegin(), m_shownFiles.cend(), [this](const GitStatus::Entry &entry) {
            return std::any_of(m_paths.cbegin(), m_paths.cend(), [&entry](const QString &path) {
                return !path.isEmpty() && GitStatus::isBelow(entry.path, path);
            });
        });
        m_files->setCurrentItem(m_files->topLevelItem(own != m_shownFiles.cend() ? int(own - m_shownFiles.cbegin()) : 0));
        showDiff();
        Q_EMIT detailsShown();
    });
    connect(GitOperations::instance(), &GitOperations::repositoryChanged, this, [this](const QString &root) {
        if (root == m_root && std::exchange(m_refreshOnChange, false)) {
            reload();
        }
    });
    if (mainWindow) {
        // Without a parent it can lie behind the main window, but it does not outlive it.
        connect(mainWindow, &QObject::destroyed, this, &QWidget::close);
    }

    resize(stateGroup(QStringLiteral("Log Window")).readEntry("Size", QSize(1000, 700)));
    reload();
}

LogWindow::~LogWindow()
{
    stateGroup(QStringLiteral("Log Window")).writeEntry("Size", size());
    m_reader.disconnect(this);
    m_detailsReader.disconnect(this);
    m_reader.waitForFinished();
    m_detailsReader.waitForFinished();
}

LogWindow *LogWindow::open(const QString &root, const QStringList &paths, QWidget *mainWindow)
{
    const QWidgetList widgets = QApplication::topLevelWidgets();
    for (QWidget *widget : widgets) {
        auto *window = qobject_cast<LogWindow *>(widget);
        if (window && window->m_root == root && window->m_paths == paths && window->isVisible()) {
            window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
            window->raise();
            window->activateWindow();
            return window;
        }
    }
    auto *window = new LogWindow(root, paths, mainWindow);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
    return window;
}

QTreeWidget *LogWindow::commits() const
{
    return m_commits;
}

QTreeWidget *LogWindow::files() const
{
    return m_files;
}

QString LogWindow::message() const
{
    return m_message->toPlainText();
}

QString LogWindow::diffText() const
{
    return m_diff->toPlainText();
}

void LogWindow::setFilter(const QString &text)
{
    m_filter->setText(text);
    m_filterTimer.stop();
    applyFilter();
}

void LogWindow::applyFilter()
{
    if (!m_filter->text().trimmed().isEmpty() && !m_complete) {
        readMore(); // all of them
    }
    showCommits();
}

void LogWindow::setAllBranches(bool all)
{
    m_allBranches->setChecked(all);
}

bool LogWindow::isReading() const
{
    return m_reader.isRunning();
}

void LogWindow::reload()
{
    if (m_reader.isRunning()) {
        m_readAgain = true;
        return;
    }
    m_all.clear();
    m_complete = false;
    m_commits->clear();
    readMore();
}

void LogWindow::readMore()
{
    if (m_complete || m_reader.isRunning()) {
        return;
    }
    GitRepository::LogQuery query;
    query.paths = m_paths;
    query.paths.removeAll(QString());
    query.allBranches = m_allBranches->isChecked();
    query.skip = int(m_all.size());
    query.count = m_filter->text().trimmed().isEmpty() ? PageSize : -1;
    m_count->setText(i18nc("@info:status", "Reading the commits…"));
    m_reader.setProperty("all", query.count < 0);
    m_reader.setFuture(QtConcurrent::run([root = m_root, query]() {
        return GitRepository(root).log(query);
    }));
}

void LogWindow::showCommits()
{
    const QString filter = m_filter->text().trimmed();
    const GitRepository::Commit *current = commitOf(m_commits->currentItem());
    const QString currentHash = current ? current->hash : QString();
    // Without a filter only the new ones are added, so the list stays where it is.
    int shown = m_commits->topLevelItemCount();
    const bool append = filter.isEmpty() && m_commits->property("filter").toString().isEmpty() && shown <= m_all.size();
    if (!append) {
        m_commits->clear();
        shown = 0;
    }
    m_commits->setProperty("filter", filter);
    const QLocale locale;
    QTreeWidgetItem *toSelect = nullptr;
    int listed = append ? shown : 0;
    for (qsizetype i = append ? shown : 0; i < m_all.size(); ++i) {
        const GitRepository::Commit &commit = m_all.at(i);
        if (!filter.isEmpty() && !matches(commit, filter)) {
            continue;
        }
        auto *item =
            new QTreeWidgetItem(m_commits, {commit.subject, commit.author, locale.toString(commit.date.toLocalTime(), QLocale::ShortFormat), commit.shortHash});
        item->setData(0, IndexRole, int(i));
        CommitList::setRefs(item, SubjectColumn, commit.refs);
        item->setFont(HashColumn, QFontDatabase::systemFont(QFontDatabase::FixedFont));
        item->setToolTip(SubjectColumn, commit.subject);
        if (commit.hash == currentHash) {
            toSelect = item;
        }
        ++listed;
    }
    if (toSelect) {
        m_commits->setCurrentItem(toSelect);
    } else if (!m_commits->currentItem() && m_commits->topLevelItemCount() > 0) {
        m_commits->setCurrentItem(m_commits->topLevelItem(0));
    }
    if (filter.isEmpty()) {
        m_count->setText(m_complete
                             ? i18ncp("@info:status", "%1 commit", "%1 commits", int(m_all.size()))
                             : i18ncp("@info:status", "%1 commit read, more while scrolling", "%1 commits read, more while scrolling", int(m_all.size())));
    } else {
        m_count->setText(i18ncp("@info:status %2 is a number", "%1 of %2 commits match", "%1 of %2 commits match", listed, int(m_all.size())));
    }
    Q_EMIT commitsShown();
}

void LogWindow::showDetails()
{
    const GitRepository::Commit *commit = commitOf(m_commits->currentItem());
    if (!commit) {
        m_message->clear();
        m_files->clear();
        m_shownFiles.clear();
        m_shownHash.clear();
        return;
    }
    if (m_detailsReader.isRunning()) {
        return; // again when it is done
    }
    m_detailsReader.setProperty("hash", commit->hash);
    m_detailsReader.setFuture(QtConcurrent::run([root = m_root, hash = commit->hash]() {
        return GitRepository(root).commitDetails(hash);
    }));
}

void LogWindow::showDiff()
{
    const QTreeWidgetItem *item = m_files->currentItem();
    const qsizetype index = item ? item->data(0, IndexRole).toInt() : m_shownFiles.size();
    m_diff->setCommit(m_root, m_shownHash, m_shownFiles, index < m_shownFiles.size() ? m_shownFiles.at(index).path : QString());
}

void LogWindow::compareCurrentFile()
{
    const QTreeWidgetItem *item = m_files->currentItem();
    const qsizetype index = item ? item->data(0, IndexRole).toInt() : m_shownFiles.size();
    if (index < m_shownFiles.size()) {
        compareWithPrevious(m_shownHash, m_shownFiles.at(index));
    }
}

const GitRepository::Commit *LogWindow::commitOf(const QTreeWidgetItem *item) const
{
    if (!item) {
        return nullptr;
    }
    const qsizetype index = item->data(0, IndexRole).toInt();
    return index < m_all.size() ? &m_all.at(index) : nullptr;
}

void LogWindow::fillCommitMenu(QMenu *menu, QTreeWidgetItem *item)
{
    const GitRepository::Commit *commit = commitOf(item);
    if (!commit) {
        return;
    }
    const QString hash = commit->hash;
    const bool busy = GitOperations::instance()->isRunning(m_root);
    QAction *copy = menu->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), i18nc("@action:inmenu", "Copy Hash"));
    copy->setObjectName(QStringLiteral("gitLogCopyHash"));
    connect(copy, &QAction::triggered, this, [hash]() {
        QApplication::clipboard()->setText(hash);
    });
    menu->addSeparator();
    QAction *branch = menu->addAction(QIcon::fromTheme(QStringLiteral("vcs-branch")), i18nc("@action:inmenu Git", "Create Branch Here…"));
    branch->setObjectName(QStringLiteral("gitLogCreateBranch"));
    branch->setEnabled(!busy);
    connect(branch, &QAction::triggered, this, [this, hash]() {
        m_refreshOnChange = true;
        NewBranchDialog::createBranch(m_root, this, hash);
    });
    QAction *tag = menu->addAction(QIcon::fromTheme(QStringLiteral("tag")), i18nc("@action:inmenu Git", "Create Tag Here…"));
    tag->setObjectName(QStringLiteral("gitLogCreateTag"));
    tag->setEnabled(!busy);
    connect(tag, &QAction::triggered, this, [this, hash]() {
        m_refreshOnChange = true;
        NewTagDialog::createTag(m_root, this, hash);
    });
    QAction *switchTo = menu->addAction(QIcon::fromTheme(QStringLiteral("vcs-pull")), i18nc("@action:inmenu Git", "Switch to This Commit…"));
    switchTo->setObjectName(QStringLiteral("gitLogSwitch"));
    switchTo->setEnabled(!busy);
    connect(switchTo, &QAction::triggered, this, [this, hash]() {
        QMessageBox question(QMessageBox::Question,
                             i18nc("@title:window", "Switch to This Commit"),
                             i18nc("@info",
                                   "The files become as they were in this commit, and you are on no branch then (a detached HEAD). To work on "
                                   "from there, create a branch at it instead."),
                             QMessageBox::Cancel,
                             this);
        QPushButton *ok = question.addButton(i18nc("@action:button", "Switch"), QMessageBox::AcceptRole);
        question.setDefaultButton(QMessageBox::Cancel);
        question.exec();
        if (question.clickedButton() == ok) {
            m_refreshOnChange = true;
            GitOperations::instance()->start(GitJob::Operation::SwitchBranch, m_root, {QStringLiteral("--detach"), hash}, this);
        }
    });
    QAction *revert = menu->addAction(QIcon::fromTheme(QStringLiteral("edit-undo")), i18nc("@action:inmenu Git", "Revert This Commit…"));
    revert->setObjectName(QStringLiteral("gitLogRevert"));
    revert->setEnabled(!busy && commit->parents.size() == 1);
    if (commit->parents.size() > 1) {
        revert->setToolTip(i18nc("@info:tooltip", "A merge cannot be reverted here."));
    }
    connect(revert, &QAction::triggered, this, [this, hash, subject = commit->subject]() {
        QMessageBox question(
            QMessageBox::Question,
            i18nc("@title:window", "Revert This Commit"),
            i18nc("@info %1 is the message of a commit", "Undo the changes of “%1” with a new commit? The commit itself stays in the history.", subject),
            QMessageBox::Cancel,
            this);
        QPushButton *ok = question.addButton(i18nc("@action:button", "Revert"), QMessageBox::AcceptRole);
        question.setDefaultButton(QMessageBox::Cancel);
        question.exec();
        if (question.clickedButton() == ok) {
            m_refreshOnChange = true;
            GitOperations::instance()->start(GitJob::Operation::RevertCommit, m_root, {hash}, this);
        }
    });
}

void LogWindow::fillFileMenu(QMenu *menu, QTreeWidgetItem *item)
{
    const qsizetype index = item->data(0, IndexRole).toInt();
    if (index >= m_shownFiles.size()) {
        return;
    }
    const GitStatus::Entry entry = m_shownFiles.at(index);
    const QString hash = m_shownHash;
    QAction *compare = menu->addAction(QIcon::fromTheme(QStringLiteral("vcs-diff")), i18nc("@action:inmenu Git", "Compare with Previous Version"));
    compare->setObjectName(QStringLiteral("gitLogCompare"));
    connect(compare, &QAction::triggered, this, [this, hash, entry]() {
        compareWithPrevious(hash, entry);
    });
    menu->setDefaultAction(compare);
    QAction *save = menu->addAction(QIcon::fromTheme(QStringLiteral("document-save-as")), i18nc("@action:inmenu Git", "Save This Version As…"));
    save->setObjectName(QStringLiteral("gitLogSaveAs"));
    save->setEnabled(entry.version != KVersionControlPlugin::RemovedVersion);
    connect(save, &QAction::triggered, this, [this, hash, path = entry.path]() {
        saveAs(hash, path);
    });
    menu->addSeparator();
    QAction *log = menu->addAction(QIcon::fromTheme(QStringLiteral("view-history")), i18nc("@action:inmenu Git", "Show Log of This File"));
    log->setObjectName(QStringLiteral("gitLogOfFile"));
    connect(log, &QAction::triggered, this, [this, path = entry.path]() {
        LogWindow::open(m_root, {path}, m_mainWindow);
    });
}

void LogWindow::compareWithPrevious(const QString &hash, const GitStatus::Entry &entry)
{
    const QString tool = DiffViewer::tool(m_root);
    const bool first = commitOf(m_commits->currentItem()) && commitOf(m_commits->currentItem())->parents.isEmpty();
    if (!tool.isEmpty() && !first) {
        // Git prepares both versions, starts the program and cleans up afterwards.
        QStringList arguments{QStringLiteral("difftool"),
                              QStringLiteral("--no-prompt"),
                              QStringLiteral("--tool=") + tool,
                              hash + QStringLiteral("^"),
                              hash,
                              QStringLiteral("--"),
                              GitRepository::literal(entry.path)};
        if (!entry.originalPath.isEmpty()) {
            arguments.append(GitRepository::literal(entry.originalPath));
        }
        QProcess process;
        process.setProgram(QStringLiteral("git"));
        process.setArguments(arguments);
        process.setWorkingDirectory(m_root);
        process.setStandardInputFile(QProcess::nullDevice());
        process.setStandardOutputFile(QProcess::nullDevice());
        if (process.startDetached()) {
            return;
        }
    }
    // As text.
    QProcess show;
    GitRepository::setUpProcess(&show, m_root);
    QStringList arguments{QStringLiteral("show"),
                          QStringLiteral("--format="),
                          QStringLiteral("-M"),
                          hash,
                          QStringLiteral("--"),
                          GitRepository::literal(entry.path)};
    if (!entry.originalPath.isEmpty()) {
        arguments.append(GitRepository::literal(entry.originalPath));
    }
    show.start(QStringLiteral("git"), arguments);
    show.waitForFinished();
    auto *dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(i18nc("@title:window %1 is a file, %2 a commit", "Changes of %1 in %2", entry.path, hash.left(10)));
    auto *layout = new QVBoxLayout(dialog);
    auto *text = new QPlainTextEdit(QString::fromUtf8(show.readAllStandardOutput()));
    text->setReadOnly(true);
    text->setLineWrapMode(QPlainTextEdit::NoWrap);
    text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    new DiffHighlighter(text->document());
    layout->addWidget(text);
    dialog->resize(900, 600);
    dialog->show();
}

void LogWindow::saveAs(const QString &hash, const QString &path)
{
    const QFileInfo info(path);
    const QString suggested =
        QDir(QDir::homePath())
            .filePath(info.completeBaseName() + QLatin1Char('-') + hash.left(7) + (info.suffix().isEmpty() ? QString() : QLatin1Char('.') + info.suffix()));
    const QString target = QFileDialog::getSaveFileName(this, i18nc("@title:window", "Save This Version As"), suggested);
    if (target.isEmpty()) {
        return;
    }
    const QString error = GitRepository(m_root).saveFileAt(hash, path, target);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, i18nc("@title:window", "Save This Version As"), error);
    }
}

#include "moc_logwindow.cpp"
