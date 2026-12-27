/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitfilelist.h"

#include "changeactions.h"
#include "diffviewer.h"
#include "gitsettings.h"
#include "lfsactions.h"
#include "lfslocks.h"
#include "newfileactions.h"
#include "state.h"

#include <KIO/ApplicationLauncherJob>
#include <KIO/JobUiDelegateFactory>
#include <KIO/OpenUrlJob>
#include <KLocalizedString>

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QScrollBar>
#include <QSortFilterProxyModel>
#include <QStyledItemDelegate>
#include <QtConcurrent>

#include <utility>

namespace
{
/// Sorts the files within their groups; the groups keep their order.
class SortModel : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        if (parent.isValid()) {
            return QSortFilterProxyModel::filterAcceptsRow(row, parent);
        }
        // A group as long as one of its files is shown.
        const QModelIndex group = sourceModel()->index(row, 0, parent);
        for (int i = 0; i < sourceModel()->rowCount(group); ++i) {
            if (QSortFilterProxyModel::filterAcceptsRow(i, group)) {
                return true;
            }
        }
        return false;
    }

    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override
    {
        if (!left.parent().isValid()) {
            return sortOrder() == Qt::AscendingOrder ? left.row() < right.row() : left.row() > right.row();
        }
        const QVariant a = left.data(GitFileModel::SortRole);
        const QVariant b = right.data(GitFileModel::SortRole);
        const QPartialOrdering order = QVariant::compare(a, b);
        if (order != QPartialOrdering::Equivalent) {
            return order == QPartialOrdering::Less;
        }
        return left.data(GitFileModel::PathRole).toString() < right.data(GitFileModel::PathRole).toString();
    }
};

/// "src/deep/file.txt" as "file.txt  src/deep", with the folder dimmed.
class CompactPathDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const QString path = index.data(GitFileModel::PathRole).toString();
        if (path.isEmpty()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        QStyleOptionViewItem item = option;
        initStyleOption(&item, index);
        const QStyle *style = item.widget ? item.widget->style() : QApplication::style();
        const QRect area = style->subElementRect(QStyle::SE_ItemViewItemText, &item, item.widget);
        item.text.clear();
        style->drawControl(QStyle::CE_ItemViewItem, &item, painter, item.widget);

        const bool isFolder = path.endsWith(QLatin1Char('/'));
        const qsizetype slash = path.lastIndexOf(QLatin1Char('/'), isFolder ? -2 : -1);
        const QString name = path.mid(slash + 1);
        const QString folder = path.left(qMax<qsizetype>(slash, 0));
        const int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, &item, item.widget) + 1;
        QRect rect = area.adjusted(margin, 0, -margin, 0);

        painter->save();
        painter->setFont(item.font);
        const bool selected = item.state & QStyle::State_Selected;
        painter->setPen(item.palette.color(selected ? QPalette::HighlightedText : QPalette::Text));
        const QString shownName = item.fontMetrics.elidedText(name, Qt::ElideMiddle, rect.width());
        painter->drawText(rect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, shownName);
        rect.setLeft(rect.left() + item.fontMetrics.horizontalAdvance(shownName) + 8);
        if (!folder.isEmpty() && rect.width() > 24) {
            QFont font = option.font;
            painter->setFont(font);
            if (!selected) {
                painter->setPen(option.palette.color(QPalette::PlaceholderText));
            }
            painter->drawText(rect,
                              Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                              QFontMetrics(font).elidedText(folder, Qt::ElideMiddle, rect.width()));
        }
        painter->restore();
    }
};

/// The group says already that a file is untracked.
class CompactStatusDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (index.data(GitFileModel::GroupRole).toInt() == GitFileModel::NewGroup) {
            option->text.clear();
        }
    }
};

KConfigGroup headerConfig()
{
    return stateGroup(QStringLiteral("File Lists"));
}
}

GitFileList::GitFileList(Form form, const QString &name, QWidget *parent)
    : QTreeView(parent)
    , m_form(form)
    , m_name(name)
    , m_model(new GitFileModel(this))
    , m_proxy(new SortModel(this))
    , m_lfsActions(new LfsActions(this))
    , m_newFileActions(new NewFileActions(this))
    , m_changeActions(new ChangeActions(this))
{
    setObjectName(name);
    m_proxy->setSourceModel(m_model);
    setModel(m_proxy);
    setUniformRowHeights(true);
    setAllColumnsShowFocus(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setTextElideMode(Qt::ElideMiddle);
    setUpHeader();
    m_proxy->setFilterKeyColumn(GitFileModel::PathColumn);
    m_proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
    const auto rememberGroup = [this](const QModelIndex &index, bool collapsed) {
        const int group = index.data(GitFileModel::GroupRole).toInt();
        if (!m_updating && collapsed) {
            m_collapsed.insert(group);
        } else if (!m_updating) {
            m_collapsed.remove(group);
        }
    };
    connect(this, &QTreeView::collapsed, this, [rememberGroup](const QModelIndex &index) {
        rememberGroup(index, true);
    });
    connect(this, &QTreeView::expanded, this, [rememberGroup](const QModelIndex &index) {
        rememberGroup(index, false);
    });

    connect(selectionModel(), &QItemSelectionModel::selectionChanged, this, [this]() {
        if (!m_updating) {
            Q_EMIT selectedPathsChanged();
        }
    });

    connect(&m_lineReader, &QFutureWatcher<QHash<QString, GitRepository::LineCount>>::finished, this, [this]() {
        if (m_linesOutdated) {
            readLineCounts();
        } else {
            m_model->setLineCounts(m_lineReader.result());
            Q_EMIT lineCountsChanged();
        }
    });
}

GitFileList::~GitFileList()
{
    if (m_saveTimer.isActive()) {
        saveHeader();
    }
    m_lineReader.disconnect(this);
}

void GitFileList::setUpHeader()
{
    QHeaderView *header = this->header();
    header->setStretchLastSection(false);
    if (m_form == Form::Compact) {
        setHeaderHidden(true);
        setItemDelegateForColumn(GitFileModel::PathColumn, new CompactPathDelegate(this));
        setItemDelegateForColumn(GitFileModel::StatusColumn, new CompactStatusDelegate(this));
        for (int column = 0; column < GitFileModel::ColumnCount; ++column) {
            header->setSectionHidden(column, column != GitFileModel::PathColumn && column != GitFileModel::StatusColumn);
        }
        header->setSectionResizeMode(GitFileModel::PathColumn, QHeaderView::Stretch);
        header->setSectionResizeMode(GitFileModel::StatusColumn, QHeaderView::ResizeToContents);
        return;
    }

    header->setSectionsMovable(true);
    header->setFirstSectionMovable(false);
    // The path gets the space that is left.
    header->setSectionResizeMode(GitFileModel::PathColumn, QHeaderView::Stretch);
    for (int column = GitFileModel::PathColumn + 1; column < GitFileModel::ColumnCount; ++column) {
        const QString title = m_model->headerData(column, Qt::Horizontal, Qt::DisplayRole).toString();
        // Of a date, not of its title.
        const QString text = column == GitFileModel::ModifiedColumn ? QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat) : title;
        header->resizeSection(column, qMax(fontMetrics().horizontalAdvance(text), fontMetrics().horizontalAdvance(title)) + 28);
    }
    header->setSectionHidden(GitFileModel::ModifiedColumn, true);
    header->setSectionHidden(GitFileModel::SizeColumn, true);
    header->setSectionHidden(GitFileModel::LockColumn, true); // until there is a lock
    setSortingEnabled(true);
    sortByColumn(GitFileModel::PathColumn, Qt::AscendingOrder);
    const QByteArray state = headerConfig().readEntry(m_name, QByteArray());
    if (!state.isEmpty() && header->restoreState(QByteArray::fromBase64(state))) {
        // Columns that did not exist when this was saved start as for a new user: hidden.
        constexpr int ColumnsBeforeTheyWereSaved = GitFileModel::LockColumn;
        m_restoredColumns = headerConfig().readEntry(m_name + QLatin1String(" Columns"), ColumnsBeforeTheyWereSaved);
        for (int column = m_restoredColumns; column < GitFileModel::ColumnCount; ++column) {
            header->setSectionHidden(column, true);
        }
    }

    header->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(header, &QHeaderView::customContextMenuRequested, this, &GitFileList::showHeaderMenu);
    // What the user changed, but not what the program sets up.
    connect(header, &QHeaderView::sectionMoved, this, &GitFileList::saveHeader);
    connect(header, &QHeaderView::sortIndicatorChanged, this, &GitFileList::saveHeader);
    // Only columns the user drags: the path column follows the width of the list, e.g. while a
    // splitter is dragged. Saving writes the file, so not for each pixel.
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(500);
    connect(&m_saveTimer, &QTimer::timeout, this, &GitFileList::saveHeader);
    connect(header, &QHeaderView::sectionResized, this, [this](int column) {
        if (column != GitFileModel::PathColumn && (QApplication::mouseButtons() & Qt::LeftButton)) {
            m_saveTimer.start();
        }
    });
}

void GitFileList::showLocks()
{
    const QStringList paths = m_model->paths();
    bool any = false;
    for (const QString &path : paths) {
        const GitRepository::LfsLock lock = m_locks->lockOf(path);
        m_model->setLock(path, {lock.owner, m_locks->description(path), lock.ours});
        any = any || !lock.id.isEmpty();
    }
    if (any) {
        setColumnShownByDefault(GitFileModel::LockColumn, true);
    }
}

void GitFileList::setColumnShownByDefault(GitFileModel::Column column, bool shown)
{
    if (m_form == Form::Full && column >= m_restoredColumns) {
        header()->setSectionHidden(column, !shown);
    }
}

void GitFileList::saveHeader() const
{
    headerConfig().writeEntry(m_name, header()->saveState().toBase64());
    headerConfig().writeEntry(m_name + QLatin1String(" Columns"), int(GitFileModel::ColumnCount));
}

void GitFileList::showHeaderMenu(const QPoint &position)
{
    QMenu menu(this);
    for (int column = GitFileModel::PathColumn + 1; column < GitFileModel::ColumnCount; ++column) {
        QAction *action = menu.addAction(m_model->headerData(column, Qt::Horizontal, Qt::DisplayRole).toString());
        action->setCheckable(true);
        action->setChecked(!header()->isSectionHidden(column));
        connect(action, &QAction::toggled, this, [this, column](bool shown) {
            header()->setSectionHidden(column, !shown);
            saveHeader();
            readLineCounts();
        });
    }
    menu.exec(header()->mapToGlobal(position));
}

void GitFileList::setCheckable(bool checkable)
{
    m_model->setCheckable(checkable);
}

GitFileModel *GitFileList::files() const
{
    return m_model;
}

void GitFileList::setFiles(const QString &root, const QList<GitStatus::Entry> &files)
{
    const QStringList selected = selectedPaths();
    const QString current = currentPath();
    const int scrollPosition = verticalScrollBar()->value();

    m_updating = true;
    m_root = root;
    m_filled = true;
    m_model->setFiles(root, files);
    if (!m_locks || m_locks->root() != root) {
        if (m_locks) {
            m_locks->disconnect(this);
        }
        m_locks = LfsLocks::of(root);
        connect(m_locks, &LfsLocks::changed, this, &GitFileList::showLocks);
    }
    showLocks();
    setUpGroups();
    const QModelIndex currentIndex = proxyIndexOf(current);
    if (currentIndex.isValid()) {
        selectionModel()->setCurrentIndex(currentIndex, QItemSelectionModel::NoUpdate);
    }
    setSelectedPaths(selected);
    verticalScrollBar()->setValue(scrollPosition);
    m_updating = false;
    viewport()->update();
    if (current != currentPath()) {
        Q_EMIT currentPathChanged();
    }
    readLineCounts();
}

void GitFileList::setUpGroups()
{
    const bool updating = std::exchange(m_updating, true);
    for (int row = 0; row < m_proxy->rowCount(); ++row) {
        const QModelIndex group = m_proxy->index(row, 0);
        setFirstColumnSpanned(row, QModelIndex(), true);
        setExpanded(group, !m_collapsed.contains(group.data(GitFileModel::GroupRole).toInt()));
    }
    m_updating = updating;
}

void GitFileList::setFilter(const QString &text)
{
    m_proxy->setFilterFixedString(text);
    setUpGroups();
}

void GitFileList::setLinesCounted(bool counted)
{
    m_linesCounted = counted;
}

GitRepository::LineCount GitFileList::totalLines() const
{
    return m_model->totalLines();
}

void GitFileList::clear()
{
    m_updating = true;
    m_filled = false;
    m_root.clear();
    m_model->setFiles(QString(), {});
    m_updating = false;
}

void GitFileList::readLineCounts()
{
    const bool shown = !header()->isSectionHidden(GitFileModel::AddedColumn) || !header()->isSectionHidden(GitFileModel::RemovedColumn);
    if (m_model->rowCount() == 0) {
        Q_EMIT lineCountsChanged();
        return;
    }
    if (!shown && !m_linesCounted) {
        return;
    }
    // After the list is shown: git has to compare the content of all files.
    m_linesOutdated = m_lineReader.isRunning();
    if (!m_linesOutdated) {
        m_lineReader.setFuture(QtConcurrent::run([root = m_root]() {
            return GitRepository(root).lineCounts();
        }));
    }
}

QString GitFileList::pathOf(const QModelIndex &proxyIndex) const
{
    return proxyIndex.data(GitFileModel::PathRole).toString();
}

QModelIndex GitFileList::proxyIndexOf(const QString &path) const
{
    return m_proxy->mapFromSource(m_model->indexOf(path));
}

QString GitFileList::fullPath(const QString &path) const
{
    return QDir::cleanPath(QDir(m_root).filePath(path));
}

QStringList GitFileList::selectedPaths() const
{
    QStringList paths;
    for (int group = 0; group < m_proxy->rowCount(); ++group) {
        const QModelIndex parent = m_proxy->index(group, 0);
        for (int row = 0; row < m_proxy->rowCount(parent); ++row) {
            if (selectionModel()->isRowSelected(row, parent)) {
                paths.append(pathOf(m_proxy->index(row, 0, parent)));
            }
        }
    }
    return paths;
}

void GitFileList::setSelectedPaths(const QStringList &paths)
{
    selectionModel()->clearSelection();
    for (const QString &path : paths) {
        const QModelIndex index = proxyIndexOf(path);
        if (index.isValid()) {
            selectionModel()->select(index, QItemSelectionModel::Select | QItemSelectionModel::Rows);
        }
    }
}

QString GitFileList::currentPath() const
{
    return pathOf(currentIndex());
}

void GitFileList::setCurrentPath(const QString &path)
{
    setCurrentIndex(proxyIndexOf(path));
}

void GitFileList::currentChanged(const QModelIndex &current, const QModelIndex &previous)
{
    QTreeView::currentChanged(current, previous);
    if (!m_updating) {
        Q_EMIT currentPathChanged();
    }
}

void GitFileList::paintEvent(QPaintEvent *event)
{
    QTreeView::paintEvent(event);
    if (m_filled && m_proxy->rowCount() == 0) {
        QPainter painter(viewport());
        painter.setPen(palette().color(QPalette::PlaceholderText));
        painter.drawText(viewport()->rect().adjusted(8, 8, -8, -8),
                         Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                         m_model->rowCount() == 0 ? i18nc("@info Git", "No changes") : i18nc("@info", "No matches"));
    }
}

void GitFileList::toggleSelected(const QString &clicked)
{
    const QStringList paths = selectedPaths();
    QString reference = clicked;
    if (reference.isEmpty()) {
        reference = paths.contains(currentPath()) || paths.isEmpty() ? currentPath() : paths.constFirst();
    }
    const Qt::CheckState state = m_model->nextCheckState(reference);
    for (const QString &path : paths.isEmpty() ? QStringList{reference} : paths) {
        if (!m_model->isLocked(path)) {
            m_model->setCheckState(path, state == Qt::PartiallyChecked && !m_model->offersPartialCheck(path) ? Qt::Checked : state);
        }
    }
}

void GitFileList::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Copy)) {
        QApplication::clipboard()->setText(selectedPaths().join(QLatin1Char('\n')));
        return;
    }
    const QString current = currentPath();
    if (!current.isEmpty() && event->modifiers() == Qt::NoModifier) {
        if (event->key() == Qt::Key_Space && m_model->isCheckable()) {
            toggleSelected();
            return;
        }
        // Not passed on: in a dialog it would press the default button.
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            activateFile(current);
            return;
        }
    }
    QTreeView::keyPressEvent(event);
}

void GitFileList::mouseDoubleClickEvent(QMouseEvent *event)
{
    // Not activated(): with "single click opens files" each click would start the diff program.
    const QModelIndex index = indexAt(event->position().toPoint());
    const QString path = pathOf(index);
    if (event->button() != Qt::LeftButton || path.isEmpty()) {
        QTreeView::mouseDoubleClickEvent(event);
        return;
    }
    if (!checkBoxAt(event->position().toPoint()).isEmpty()) {
        // Two quick clicks on the check box.
        m_groupCheck = groupCheckBoxAt(event);
        if (m_groupCheck.isEmpty()) {
            QTreeView::mouseDoubleClickEvent(event);
        }
        return;
    }
    activateFile(path);
}

QString GitFileList::checkBoxAt(const QPoint &position) const
{
    const QModelIndex index = indexAt(position);
    const QString path = pathOf(index);
    if (path.isEmpty() || !m_model->isCheckable() || index.column() != GitFileModel::PathColumn) {
        return QString();
    }
    QStyleOptionViewItem option;
    initViewItemOption(&option);
    option.rect = visualRect(index);
    option.features |= QStyleOptionViewItem::HasCheckIndicator;
    return style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &option, this).contains(position) ? path : QString();
}

QString GitFileList::groupCheckBoxAt(const QMouseEvent *event) const
{
    // As in TortoiseGit: the check box of one of several selected files is for all of them.
    if (event->button() != Qt::LeftButton || event->modifiers() != Qt::NoModifier) {
        return QString();
    }
    const QString path = checkBoxAt(event->position().toPoint());
    const QStringList selected = selectedPaths();
    return selected.size() > 1 && selected.contains(path) && !m_model->isLocked(path) ? path : QString();
}

void GitFileList::mousePressEvent(QMouseEvent *event)
{
    // The selection stays.
    m_groupCheck = groupCheckBoxAt(event);
    if (m_groupCheck.isEmpty()) {
        QTreeView::mousePressEvent(event);
    }
}

void GitFileList::mouseMoveEvent(QMouseEvent *event)
{
    // Qt would select from where the last click before was, as the press did not reach it.
    if (m_groupCheck.isEmpty()) {
        QTreeView::mouseMoveEvent(event);
    }
}

void GitFileList::mouseReleaseEvent(QMouseEvent *event)
{
    const QString pressed = std::exchange(m_groupCheck, QString());
    if (pressed.isEmpty()) {
        QTreeView::mouseReleaseEvent(event);
        return;
    }
    if (checkBoxAt(event->position().toPoint()) == pressed) {
        toggleSelected(pressed);
    }
}

void GitFileList::activateFile(const QString &path)
{
    const GitStatus::Entry *entry = m_model->entry(m_model->indexOf(path));
    if (!entry) {
        return;
    }
    const bool versioned = !entry->untracked && entry->version != KVersionControlPlugin::IgnoredVersion;
    switch (GitSettings::instance()->doubleClick()) {
    case GitSettings::DoubleClick::UnifiedDiff:
        if (versioned) {
            DiffViewer::showUnified(m_root, {*entry}, window());
            return;
        }
        break;
    case GitSettings::DoubleClick::Open:
        if (QFileInfo::exists(fullPath(path))) {
            open(path, false);
            return;
        }
        break; // deleted: its changes can be shown
    case GitSettings::DoubleClick::Compare:
        break;
    }
    compareWithBase(path);
}

void GitFileList::compareWithBase(const QString &path)
{
    const GitStatus::Entry *entry = m_model->entry(m_model->indexOf(path));
    if (!entry) {
        return;
    }
    if (entry->untracked || entry->version == KVersionControlPlugin::IgnoredVersion) {
        open(path, false); // nothing to compare with
    } else {
        DiffViewer::compareWithBase(m_root, *entry, window());
    }
}

void GitFileList::open(const QString &path, bool choose)
{
    const QUrl url = QUrl::fromLocalFile(fullPath(path));
    if (choose) {
        auto *job = new KIO::ApplicationLauncherJob(); // asks for the application
        job->setUrls({url});
        job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, window()));
        job->start();
        return;
    }
    auto *job = new KIO::OpenUrlJob(url);
    job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, window()));
    job->setRunExecutables(false); // scripts are shown, not started
    job->start();
}

void GitFileList::setCommitOffered(bool offered)
{
    m_commitOffered = offered;
}

void GitFileList::setShowInViewOffered(bool offered)
{
    m_showInViewOffered = offered;
}

void GitFileList::fillContextMenu(QMenu *menu)
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        return;
    }
    QList<GitStatus::Entry> versioned;
    QStringList newFiles;
    bool ignored = false;
    for (const QString &path : paths) {
        const GitStatus::Entry *entry = m_model->entry(m_model->indexOf(path));
        if (entry->version == KVersionControlPlugin::IgnoredVersion) {
            ignored = true;
        } else if (entry->untracked) {
            newFiles.append(path);
        } else {
            versioned.append(*entry);
        }
    }
    const bool single = paths.size() == 1;
    const QString first = paths.constFirst();
    const auto add = [menu](const char *name, const QString &icon, const QString &text) {
        QAction *action = menu->addAction(QIcon::fromTheme(icon), text);
        action->setObjectName(QLatin1String(name));
        return action;
    };

    // Shown in bold: what a double click does.
    const GitSettings::DoubleClick doubleClick = GitSettings::instance()->doubleClick();
    const bool opens = versioned.isEmpty() || (doubleClick == GitSettings::DoubleClick::Open && QFileInfo::exists(fullPath(first)));
    if (!versioned.isEmpty() && newFiles.isEmpty() && !ignored) {
        if (single) {
            QAction *compare = add("compare", QStringLiteral("vcs-diff"), i18nc("@action:inmenu Git", "Compare with Base"));
            connect(compare, &QAction::triggered, this, [this, first]() {
                compareWithBase(first);
            });
            menu->setDefaultAction(compare);
        }
        QAction *unified = add("unifiedDiff", QStringLiteral("text-x-patch"), i18nc("@action:inmenu Git", "Show Changes as Unified Diff"));
        connect(unified, &QAction::triggered, this, [this, versioned]() {
            DiffViewer::showUnified(m_root, versioned, window());
        });
        if (single && doubleClick == GitSettings::DoubleClick::UnifiedDiff) {
            menu->setDefaultAction(unified);
        }
        menu->addSeparator();
    }
    if (m_commitOffered && !ignored) {
        connect(add("commit", QStringLiteral("vcs-commit"), i18nc("@action:inmenu Git", "Commit…")), &QAction::triggered, this, [this, paths]() {
            Q_EMIT commitRequested(paths);
        });
    }
    if (newFiles.isEmpty() && !ignored) {
        QList<ChangeActions::Item> items;
        for (const GitStatus::Entry &entry : std::as_const(versioned)) {
            items.append({entry.path, entry.version});
        }
        const QList<QAction *> actions = m_changeActions->actionsFor(m_root, items);
        if (!actions.isEmpty()) {
            menu->addSeparator();
            menu->addActions(actions);
        }
    }
    if (versioned.isEmpty() && !ignored) {
        menu->addActions(m_newFileActions->actionsFor(m_root, newFiles));
    }
    if (!ignored) {
        QStringList versionedFiles;
        for (const GitStatus::Entry &entry : std::as_const(versioned)) {
            versionedFiles.append(entry.path);
        }
        menu->addActions(m_lfsActions->actionsFor(m_root, newFiles, versionedFiles));
    }
    menu->addSeparator();
    if (single && QFileInfo::exists(fullPath(first))) {
        QAction *openAction = add("open", QStringLiteral("document-open"), i18nc("@action:inmenu", "Open"));
        connect(openAction, &QAction::triggered, this, [this, first]() {
            open(first, false);
        });
        if (opens) {
            menu->setDefaultAction(openAction);
        }
        connect(add("openWith", QStringLiteral("system-run"), i18nc("@action:inmenu", "Open With…")), &QAction::triggered, this, [this, first]() {
            open(first, true);
        });
    }
    if (single && m_showInViewOffered) {
        connect(add("showInView", QStringLiteral("folder-open"), i18nc("@action:inmenu", "Go to Folder")), &QAction::triggered, this, [this, first]() {
            Q_EMIT showInViewRequested(first);
        });
    }
    menu->addSeparator();

    QMenu *copy = menu->addMenu(QIcon::fromTheme(QStringLiteral("edit-copy")), i18nc("@title:menu", "Copy to Clipboard"));
    const auto addCopy = [this, copy, paths](const char *name, const QString &text, auto convert) {
        QAction *action = copy->addAction(text);
        action->setObjectName(QLatin1String(name));
        connect(action, &QAction::triggered, this, [paths, convert]() {
            QStringList lines;
            for (const QString &path : paths) {
                lines.append(convert(path));
            }
            QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
        });
    };
    addCopy("copyFullPaths", i18nc("@action:inmenu copy to clipboard", "Full Paths"), [root = m_root](const QString &path) {
        return QDir::cleanPath(QDir(root).filePath(path));
    });
    addCopy("copyRelativePaths", i18nc("@action:inmenu copy to clipboard", "Relative Paths"), [](const QString &path) {
        return path;
    });
    addCopy("copyNames", i18nc("@action:inmenu copy to clipboard", "Names"), [](const QString &path) {
        return QFileInfo(QDir::cleanPath(path)).fileName();
    });
}

void GitFileList::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu menu(this);
    fillContextMenu(&menu);
    if (!menu.isEmpty()) {
        // With the menu key: at the current file.
        menu.exec(event->reason() == QContextMenuEvent::Keyboard ? viewport()->mapToGlobal(visualRect(currentIndex()).bottomLeft()) : event->globalPos());
    }
}

#include "moc_gitfilelist.cpp"
