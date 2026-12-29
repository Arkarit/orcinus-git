/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "stashwindow.h"

#include "commitwidgets.h"
#include "diffviewer.h"
#include "gitoperations.h"
#include "state.h"

#include <KFormat>
#include <KLocalizedString>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace
{
constexpr int CommitRole = Qt::UserRole + 1;

QPushButton *createButton(QAction *action, const char *name)
{
    auto *button = new QPushButton(action->icon(), action->text());
    button->setObjectName(QLatin1String(name));
    button->setToolTip(action->toolTip());
    button->setAutoDefault(false);
    QObject::connect(button, &QPushButton::clicked, action, &QAction::trigger);
    QObject::connect(action, &QAction::enabledChanged, button, &QWidget::setEnabled);
    return button;
}
}

StashWindow::StashWindow(const QString &root, QWidget *mainWindow)
    : QDialog(nullptr)
    , m_root(root)
{
    setObjectName(QStringLiteral("gitStashListWindow"));
    setWindowTitle(i18nc("@title:window %1 is the folder name of a repository", "%1 – Stash List", QDir(root).dirName()));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("vcs-stash")));
    setWindowFlags(Qt::Window);

    const auto createAction = [this](const char *name, const QString &icon, const QString &text, const QString &toolTip) {
        auto *action = new QAction(QIcon::fromTheme(icon), text, this);
        action->setObjectName(QLatin1String(name));
        action->setToolTip(toolTip);
        return action;
    };
    m_view = createAction("gitStashView",
                          QStringLiteral("vcs-diff"),
                          i18nc("@action Git: show the changes of a stash", "&View"),
                          i18nc("@info:tooltip", "Show all changes of the stash as text"));
    m_apply = createAction("gitStashApply",
                           QStringLiteral("vcs-stash-pop"),
                           i18nc("@action Git: bring the changes of a stash back", "&Apply"),
                           i18nc("@info:tooltip", "Bring the changes back and keep the stash"));
    m_applyAndDelete = createAction("gitStashApplyAndDelete",
                                    QStringLiteral("vcs-stash-pop"),
                                    i18nc("@action Git: bring the changes of a stash back", "Apply a&nd Delete"),
                                    i18nc("@info:tooltip", "Bring the changes back and delete the stash; if they conflict, it is kept"));
    m_delete = createAction("gitStashDelete",
                            QStringLiteral("edit-delete"),
                            i18nc("@action Git: delete a stash", "&Delete…"),
                            i18nc("@info:tooltip", "Delete the stash with its changes"));

    auto *layout = new QVBoxLayout(this);
    auto *splitter = new QSplitter(Qt::Vertical);
    splitter->setChildrenCollapsible(false);
    m_stashes = new QTreeWidget;
    m_stashes->setObjectName(QStringLiteral("gitStashList"));
    m_stashes->setColumnCount(3);
    m_stashes->setHeaderLabels({i18nc("@title:column", "Name"), i18nc("@title:column Git", "Branch"), i18nc("@title:column", "Date")});
    m_stashes->setRootIsDecorated(false);
    m_stashes->setUniformRowHeights(true);
    m_stashes->setAllColumnsShowFocus(true);
    m_stashes->setContextMenuPolicy(Qt::CustomContextMenu);
    m_stashes->header()->setStretchLastSection(false);
    m_stashes->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_stashes->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_stashes->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    splitter->addWidget(m_stashes);

    m_files = new QTreeWidget;
    m_files->setObjectName(QStringLiteral("gitStashListFiles"));
    m_files->setColumnCount(2);
    m_files->setHeaderLabels({i18nc("@title:column", "Path"), i18nc("@title:column", "Status")});
    m_files->setRootIsDecorated(false);
    m_files->setUniformRowHeights(true);
    m_files->setTextElideMode(Qt::ElideMiddle);
    m_files->header()->setStretchLastSection(false);
    m_files->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_files->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_diff = new CommitDiffView;
    m_diff->setObjectName(QStringLiteral("gitStashListDiff"));
    auto *changes = new QSplitter(Qt::Horizontal);
    changes->setChildrenCollapsible(false);
    changes->addWidget(m_files);
    changes->addWidget(m_diff);
    changes->setStretchFactor(0, 2);
    changes->setStretchFactor(1, 3);
    changes->setSizes({400, 600});
    splitter->addWidget(changes);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 2);
    splitter->setSizes({180, 360});
    layout->addWidget(splitter, 1);

    m_status = new QLabel;
    m_status->setObjectName(QStringLiteral("gitStashListStatus"));
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    auto *bottom = new QHBoxLayout;
    bottom->addWidget(createButton(m_delete, "gitStashDeleteButton"));
    bottom->addStretch();
    bottom->addWidget(createButton(m_apply, "gitStashApplyButton"));
    bottom->addWidget(createButton(m_applyAndDelete, "gitStashApplyAndDeleteButton"));
    auto *close = new QPushButton(QIcon::fromTheme(QStringLiteral("window-close")), i18nc("@action:button", "Close"));
    close->setAutoDefault(false);
    bottom->addWidget(close);
    layout->addLayout(bottom);

    connect(close, &QPushButton::clicked, this, &QWidget::close);
    connect(m_view, &QAction::triggered, this, &StashWindow::view);
    connect(m_apply, &QAction::triggered, this, [this]() {
        start(GitJob::Operation::ApplyStash);
    });
    connect(m_applyAndDelete, &QAction::triggered, this, [this]() {
        start(GitJob::Operation::PopStash);
    });
    connect(m_delete, &QAction::triggered, this, &StashWindow::deleteCurrent);
    connect(m_stashes, &QTreeWidget::currentItemChanged, this, &StashWindow::showFiles);
    // Not itemActivated(): with "single click opens files" each click would open something.
    connect(m_stashes, &QTreeWidget::itemDoubleClicked, this, &StashWindow::view);
    connect(m_stashes, &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        if (m_stashes->itemAt(position)) {
            QMenu menu(this);
            fillMenu(&menu);
            menu.exec(m_stashes->viewport()->mapToGlobal(position));
        }
    });
    connect(m_files, &QTreeWidget::currentItemChanged, this, &StashWindow::showDiff);
    const auto compare = [this]() {
        if (const GitStatus::Entry *entry = currentFile()) {
            DiffViewer::compareWithParent(m_root, GitRepository::stashCommitOf(currentCommit(), *entry), !entry->untracked, *entry, this);
        }
    };
    connect(m_files, &QTreeWidget::itemDoubleClicked, this, compare);
    for (const int key : {Qt::Key_Return, Qt::Key_Enter}) {
        connect(new QShortcut(QKeySequence(key), m_files, nullptr, nullptr, Qt::WidgetShortcut), &QShortcut::activated, this, compare);
        connect(new QShortcut(QKeySequence(key), m_stashes, nullptr, nullptr, Qt::WidgetShortcut), &QShortcut::activated, this, &StashWindow::view);
    }
    connect(new QShortcut(QKeySequence(Qt::Key_Delete), m_stashes, nullptr, nullptr, Qt::WidgetShortcut), &QShortcut::activated, m_delete, &QAction::trigger);
    connect(new QShortcut(QKeySequence(QKeySequence::Refresh), this), &QShortcut::activated, this, &StashWindow::read);
    connect(GitOperations::instance(), &GitOperations::repositoryChanged, this, [this](const QString &root, const QString &message) {
        if (root == m_root) {
            read();
            if (!message.isEmpty()) {
                m_status->setText(message);
            }
        }
    });
    connect(GitOperations::instance(), &GitOperations::runningChanged, this, &StashWindow::updateActions);
    if (mainWindow) {
        // Without a parent it can lie behind the main window, but it does not outlive it.
        connect(mainWindow, &QObject::destroyed, this, &QWidget::close);
    }

    read();
    resize(stateGroup(QStringLiteral("Stash List Window")).readEntry("Size", QSize(1000, 600)));
}

StashWindow::~StashWindow()
{
    stateGroup(QStringLiteral("Stash List Window")).writeEntry("Size", size());
}

StashWindow *StashWindow::open(const QString &root, QWidget *mainWindow)
{
    const QWidgetList widgets = QApplication::topLevelWidgets();
    for (QWidget *widget : widgets) {
        auto *window = qobject_cast<StashWindow *>(widget);
        if (window && window->m_root == root && window->isVisible()) {
            window->read();
            window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
            window->raise();
            window->activateWindow();
            return window;
        }
    }
    auto *window = new StashWindow(root, mainWindow);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
    return window;
}

QString StashWindow::shownName(const GitRepository::Stash &stash)
{
    if (!stash.message.isEmpty()) {
        return stash.message;
    }
    return stash.branch.isEmpty() ? i18nc("@item a stash without a name", "Changes without a branch")
                                  : i18nc("@item a stash without a name, %1 is a branch", "Changes on %1", stash.branch);
}

QTreeWidget *StashWindow::stashes() const
{
    return m_stashes;
}

QTreeWidget *StashWindow::files() const
{
    return m_files;
}

QString StashWindow::diffText() const
{
    return m_diff->toPlainText();
}

void StashWindow::fillMenu(QMenu *menu)
{
    menu->addActions({m_view, m_apply, m_applyAndDelete});
    menu->addSeparator();
    menu->addAction(m_delete);
    menu->setDefaultAction(m_view); // what a double click does
}

void StashWindow::read()
{
    // At once; reading the list is quick.
    const QList<GitRepository::Stash> list = GitRepository(m_root).stashes();
    const QString before = currentCommit();
    const int row = m_stashes->indexOfTopLevelItem(m_stashes->currentItem());
    {
        const QSignalBlocker blocker(m_stashes);
        m_stashes->clear();
        const KFormat format;
        QTreeWidgetItem *current = nullptr;
        for (const GitRepository::Stash &stash : list) {
            auto *item = new QTreeWidgetItem(m_stashes, {shownName(stash), stash.branch, format.formatRelativeDateTime(stash.date, QLocale::ShortFormat)});
            item->setData(0, CommitRole, stash.commit);
            item->setToolTip(0, shownName(stash));
            if (stash.commit == before) {
                current = item;
            }
        }
        // The one that took the place of a deleted one, otherwise the newest.
        m_stashes->setCurrentItem(current ? current : m_stashes->topLevelItem(std::clamp(row, 0, std::max(0, int(list.size()) - 1))));
    }
    m_status->setText(list.isEmpty() ? i18nc("@info:status", "There are no stashes.") : i18ncp("@info:status", "%1 stash", "%1 stashes", int(list.size())));
    if (currentCommit() != before || before.isEmpty()) {
        showFiles();
    }
    updateActions();
}

void StashWindow::showFiles()
{
    const QString commit = currentCommit();
    m_shownFiles = commit.isEmpty() ? QList<GitStatus::Entry>() : GitRepository(m_root).stashFiles(commit);
    {
        const QSignalBlocker blocker(m_files);
        m_files->clear();
        for (const GitStatus::Entry &entry : std::as_const(m_shownFiles)) {
            auto *item =
                new QTreeWidgetItem(m_files, {entry.path, entry.untracked ? i18nc("@item:intable git file state", "Untracked") : GitStatus::stateText(entry)});
            if (!entry.originalPath.isEmpty()) {
                item->setToolTip(0, i18nc("@info:tooltip %1 is the old path", "Renamed from %1", entry.originalPath));
            }
        }
        m_files->setCurrentItem(m_files->topLevelItem(0));
    }
    showDiff();
    updateActions();
}

const GitStatus::Entry *StashWindow::currentFile() const
{
    const int row = m_files->indexOfTopLevelItem(m_files->currentItem());
    return row >= 0 && row < m_shownFiles.size() ? &m_shownFiles.at(row) : nullptr;
}

void StashWindow::showDiff()
{
    const GitStatus::Entry *entry = currentFile();
    m_diff->setCommit(m_root, entry ? GitRepository::stashCommitOf(currentCommit(), *entry) : QString(), m_shownFiles, entry ? entry->path : QString());
}

void StashWindow::updateActions()
{
    const bool chosen = !currentCommit().isEmpty();
    const bool idle = !GitOperations::instance()->isRunning(m_root);
    m_view->setEnabled(chosen);
    // The buttons follow enabledChanged(), and actions start enabled.
    m_apply->setEnabled(chosen && idle);
    m_applyAndDelete->setEnabled(chosen && idle);
    m_delete->setEnabled(chosen && idle);
}

QString StashWindow::currentCommit() const
{
    const QTreeWidgetItem *item = m_stashes->currentItem();
    return item ? item->data(0, CommitRole).toString() : QString();
}

QString StashWindow::currentName() const
{
    const QTreeWidgetItem *item = m_stashes->currentItem();
    return item ? item->text(0) : QString();
}

void StashWindow::view()
{
    if (!currentCommit().isEmpty()) {
        DiffViewer::showStash(m_root, currentCommit(), currentName(), this);
    }
}

void StashWindow::start(GitJob::Operation operation)
{
    if (!currentCommit().isEmpty()) {
        GitOperations::instance()->start(operation, m_root, {currentCommit()}, this);
    }
}

void StashWindow::deleteCurrent()
{
    const QString commit = currentCommit();
    const QString name = currentName();
    if (commit.isEmpty()) {
        return;
    }
    QMessageBox question(QMessageBox::Warning,
                         i18nc("@title:window", "Delete Stash"),
                         i18nc("@info %1 is the name of a stash", "Delete the stash “%1”? Its changes are lost.", name),
                         QMessageBox::Cancel,
                         this);
    question.setTextFormat(Qt::PlainText);
    QPushButton *remove = question.addButton(i18nc("@action:button", "Delete"), QMessageBox::DestructiveRole);
    question.setDefaultButton(QMessageBox::Cancel);
    question.exec();
    if (question.clickedButton() != remove) {
        return;
    }
    const QString error = GitRepository(m_root).dropStash(commit);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, i18nc("@title:window", "Delete Stash"), error);
        return;
    }
    GitOperations::instance()->notifyChanged(m_root, i18nc("@info:status %1 is the name of a stash", "Deleted the stash “%1”.", name));
}

#include "moc_stashwindow.cpp"
