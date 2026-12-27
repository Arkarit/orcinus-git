/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitfilemodel.h"

#include <KColorScheme>
#include <KFormat>
#include <KLocalizedString>

#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QLocale>
#include <QMimeDatabase>

namespace
{
QString groupTitle(GitFileModel::Group group, int count)
{
    switch (group) {
    case GitFileModel::ConflictGroup:
        return i18nc("@title:group Git, with the number of files", "Conflicts (%1)", count);
    case GitFileModel::ChangeGroup:
        return i18nc("@title:group Git, with the number of files", "Modified Files (%1)", count);
    case GitFileModel::NewGroup:
        return i18nc("@title:group Git, with the number of files", "Untracked Files (%1)", count);
    case GitFileModel::IgnoredGroup:
        return i18nc("@title:group Git, with the number of files", "Ignored Files (%1)", count);
    case GitFileModel::GroupCount:
        break;
    }
    return QString();
}

GitFileModel::Group groupOf(const GitStatus::Entry &entry)
{
    if (entry.version == KVersionControlPlugin::ConflictingVersion) {
        return GitFileModel::ConflictGroup;
    }
    if (entry.version == KVersionControlPlugin::IgnoredVersion) {
        return GitFileModel::IgnoredGroup;
    }
    return entry.untracked ? GitFileModel::NewGroup : GitFileModel::ChangeGroup;
}

/// The colors mean the same as in TortoiseGit, but come from the color scheme.
QVariant colorOf(const GitStatus::Entry &entry)
{
    const KColorScheme scheme(QPalette::Active, KColorScheme::View);
    switch (entry.version) {
    case KVersionControlPlugin::UnversionedVersion:
        return QVariant();
    case KVersionControlPlugin::IgnoredVersion:
        return scheme.foreground(KColorScheme::InactiveText);
    case KVersionControlPlugin::AddedVersion:
        return scheme.foreground(KColorScheme::VisitedText);
    case KVersionControlPlugin::RemovedVersion:
    case KVersionControlPlugin::ConflictingVersion:
        return scheme.foreground(KColorScheme::NegativeText);
    default:
        return scheme.foreground(KColorScheme::LinkText);
    }
}

QIcon iconOf(const QString &path)
{
    if (path.endsWith(QLatin1Char('/'))) {
        return QIcon::fromTheme(QStringLiteral("folder"));
    }
    static const QMimeDatabase database;
    return QIcon::fromTheme(database.mimeTypeForFile(path, QMimeDatabase::MatchExtension).iconName(), QIcon::fromTheme(QStringLiteral("unknown")));
}

constexpr quintptr GroupId = 0; // otherwise the row of the group + 1
}

GitFileModel::GitFileModel(QObject *parent)
    : QAbstractItemModel(parent)
{
}

GitFileModel::~GitFileModel() = default;

void GitFileModel::setCheckable(bool checkable)
{
    m_checkable = checkable;
}

bool GitFileModel::isCheckable() const
{
    return m_checkable;
}

void GitFileModel::setPartialCheckOffered(bool offered)
{
    m_partialCheckOffered = offered;
}

bool GitFileModel::offersPartialCheck(const QString &path) const
{
    const File *found = file(path);
    return m_partialCheckOffered && found && found->entry.isPartlyStaged();
}

void GitFileModel::setFiles(const QString &root, const QList<GitStatus::Entry> &files)
{
    QList<File> groups[GroupCount];
    for (const GitStatus::Entry &entry : files) {
        File file;
        file.entry = entry;
        groups[groupOf(entry)].append(file);
    }

    // The same files in the same groups, e.g. read again after a file was saved: only their data
    // changes. A reset would build the whole list anew, and the line counts would be gone until
    // they are read again.
    bool same = root == m_root;
    qsizetype groupRow = 0;
    for (int group = 0; same && group < GroupCount; ++group) {
        if (groups[group].isEmpty()) {
            continue;
        }
        same = groupRow < m_groups.size() && m_groups.at(groupRow).group == group && m_groups.at(groupRow).files.size() == groups[group].size();
        for (qsizetype row = 0; same && row < groups[group].size(); ++row) {
            same = m_groups.at(groupRow).files.at(row).entry.path == groups[group].at(row).entry.path;
        }
        ++groupRow;
    }
    if (same && groupRow == m_groups.size()) {
        for (qsizetype row = 0; row < m_groups.size(); ++row) {
            GroupFiles &group = m_groups[row];
            for (qsizetype fileRow = 0; fileRow < group.files.size(); ++fileRow) {
                File &file = group.files[fileRow];
                file.entry = groups[group.group].at(fileRow).entry;
                file.infoRead = false; // the size and the date may have changed
            }
            if (!group.files.isEmpty()) {
                const QModelIndex parent = index(int(row), 0);
                Q_EMIT dataChanged(index(0, 0, parent), index(int(group.files.size()) - 1, ColumnCount - 1, parent));
            }
        }
        return;
    }

    beginResetModel();
    m_root = root;
    m_groups.clear();
    m_positions.clear();
    for (int group = 0; group < GroupCount; ++group) {
        if (groups[group].isEmpty()) {
            continue;
        }
        for (qsizetype row = 0; row < groups[group].size(); ++row) {
            m_positions.insert(groups[group].at(row).entry.path, {int(m_groups.size()), int(row)});
        }
        m_groups.append({Group(group), groups[group]});
    }
    endResetModel();
}

void GitFileModel::setLineCounts(const QHash<QString, GitRepository::LineCount> &counts)
{
    for (qsizetype row = 0; row < m_groups.size(); ++row) {
        GroupFiles &group = m_groups[row];
        for (File &file : group.files) {
            file.lines = counts.value(file.entry.path);
        }
        const QModelIndex parent = index(int(row), 0);
        Q_EMIT dataChanged(index(0, AddedColumn, parent), index(int(group.files.size()) - 1, RemovedColumn, parent));
    }
}

GitRepository::LineCount GitFileModel::totalLines() const
{
    GitRepository::LineCount total{0, 0};
    for (const GroupFiles &group : m_groups) {
        for (const File &file : group.files) {
            total.added += qMax(0, file.lines.added);
            total.removed += qMax(0, file.lines.removed);
        }
    }
    return total;
}

const GitFileModel::File *GitFileModel::file(const QModelIndex &index) const
{
    if (!index.isValid() || index.internalId() == GroupId) {
        return nullptr;
    }
    return &m_groups.at(qsizetype(index.internalId()) - 1).files.at(index.row());
}

const GitFileModel::File *GitFileModel::file(const QString &path) const
{
    const auto position = m_positions.constFind(path);
    return position == m_positions.constEnd() ? nullptr : &m_groups.at(position->first).files.at(position->second);
}

GitFileModel::File *GitFileModel::file(const QString &path)
{
    const auto position = m_positions.constFind(path);
    return position == m_positions.constEnd() ? nullptr : &m_groups[position->first].files[position->second];
}

const GitStatus::Entry *GitFileModel::entry(const QModelIndex &index) const
{
    const File *found = file(index);
    return found ? &found->entry : nullptr;
}

QModelIndex GitFileModel::indexOf(const QString &path) const
{
    const auto position = m_positions.constFind(path);
    return position == m_positions.constEnd() ? QModelIndex() : index(position->second, 0, index(position->first, 0));
}

Qt::CheckState GitFileModel::checkState(const QString &path) const
{
    const File *found = file(path);
    return found ? found->checkState : Qt::Unchecked;
}

void GitFileModel::setCheckState(const QString &path, Qt::CheckState state)
{
    File *found = file(path);
    if (!found || found->checkState == state) {
        return;
    }
    found->checkState = state;
    const QModelIndex changed = indexOf(path);
    Q_EMIT dataChanged(changed, changed, {Qt::CheckStateRole});
    Q_EMIT checkStateChanged(path);
}

Qt::CheckState GitFileModel::nextCheckState(const QString &path) const
{
    const File *found = file(path);
    if (!found) {
        return Qt::Unchecked;
    }
    switch (found->checkState) {
    case Qt::PartiallyChecked:
        return Qt::Checked;
    case Qt::Checked:
        return Qt::Unchecked;
    case Qt::Unchecked:
        return offersPartialCheck(path) ? Qt::PartiallyChecked : Qt::Checked;
    }
    return Qt::Unchecked;
}

void GitFileModel::setLocked(const QString &path, bool locked)
{
    if (File *found = file(path)) {
        found->locked = locked;
    }
}

bool GitFileModel::isLocked(const QString &path) const
{
    const File *found = file(path);
    return found && found->locked;
}

void GitFileModel::setNote(const QString &path, const QString &note)
{
    if (File *found = file(path)) {
        found->note = note;
    }
}

QStringList GitFileModel::paths() const
{
    return m_positions.keys();
}

void GitFileModel::setLock(const QString &path, const Lock &lock)
{
    File *found = file(path);
    if (!found || (found->lock.owner == lock.owner && found->lock.description == lock.description)) {
        return;
    }
    found->lock = lock;
    const QModelIndex changed = indexOf(path);
    Q_EMIT dataChanged(changed, changed.siblingAtColumn(ColumnCount - 1));
}

QModelIndex GitFileModel::index(int row, int column, const QModelIndex &parent) const
{
    if (!hasIndex(row, column, parent)) {
        return QModelIndex();
    }
    return createIndex(row, column, parent.isValid() ? quintptr(parent.row()) + 1 : GroupId);
}

QModelIndex GitFileModel::parent(const QModelIndex &index) const
{
    if (!index.isValid() || index.internalId() == GroupId) {
        return QModelIndex();
    }
    return createIndex(int(index.internalId()) - 1, 0, GroupId);
}

int GitFileModel::rowCount(const QModelIndex &parent) const
{
    if (!parent.isValid()) {
        return int(m_groups.size());
    }
    return parent.internalId() == GroupId && parent.column() == 0 ? int(m_groups.at(parent.row()).files.size()) : 0;
}

int GitFileModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)
    return ColumnCount;
}

QVariant GitFileModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid()) {
        return QVariant();
    }
    if (const File *found = file(index)) {
        return fileData(*found, m_groups.at(qsizetype(index.internalId()) - 1).group, index.column(), role);
    }
    return groupData(m_groups.at(index.row()), index.column(), role);
}

QVariant GitFileModel::groupData(const GroupFiles &group, int column, int role) const
{
    if (role == GroupRole || role == SortRole) {
        return int(group.group);
    }
    if (column != PathColumn) {
        return QVariant();
    }
    switch (role) {
    case Qt::DisplayRole:
        return groupTitle(group.group, int(group.files.size()));
    case Qt::FontRole: {
        QFont font;
        font.setBold(true);
        return font;
    }
    case Qt::ToolTipRole:
        if (group.group == NewGroup) {
            return i18nc("@info:tooltip", "Git does not know these files yet. Add them, ignore them, or check them when you commit.");
        }
        break;
    default:
        break;
    }
    return QVariant();
}

void GitFileModel::readInfo(const File &file) const
{
    if (file.infoRead) {
        return;
    }
    file.infoRead = true;
    const QFileInfo info(QDir(m_root).filePath(file.entry.path));
    if (info.exists()) {
        file.modified = info.lastModified();
        file.size = info.isDir() ? -1 : info.size();
    }
}

QVariant GitFileModel::fileData(const File &file, Group group, int column, int role) const
{
    const GitStatus::Entry &entry = file.entry;
    switch (role) {
    case PathRole:
        return entry.path;
    case GroupRole:
        return int(group);
    case Qt::ForegroundRole:
        return colorOf(entry);
    case Qt::FontRole:
        if (column == PathColumn && (entry.version == KVersionControlPlugin::RemovedVersion || entry.version == KVersionControlPlugin::ConflictingVersion)) {
            QFont font;
            font.setStrikeOut(entry.version == KVersionControlPlugin::RemovedVersion); // color is not the only sign
            font.setBold(entry.version == KVersionControlPlugin::ConflictingVersion);
            return font;
        }
        return QVariant();
    case Qt::TextAlignmentRole:
        return column == AddedColumn || column == RemovedColumn || column == SizeColumn ? QVariant(Qt::AlignRight | Qt::AlignVCenter) : QVariant();
    case Qt::DecorationRole:
        if (column == StatusColumn && !file.lock.owner.isEmpty() && !file.lock.ours) {
            return QIcon::fromTheme(QStringLiteral("object-locked"));
        }
        return column == PathColumn ? QVariant(iconOf(entry.path)) : QVariant();
    case Qt::CheckStateRole:
        return column == PathColumn && m_checkable ? QVariant(file.checkState) : QVariant();
    case Qt::ToolTipRole: {
        QString text = entry.originalPath.isEmpty()
            ? entry.path.toHtmlEscaped()
            : i18nc("@info:tooltip Git: the old and the new name of a file", "%1 → %2", entry.originalPath.toHtmlEscaped(), entry.path.toHtmlEscaped());
        if (!file.note.isEmpty()) {
            text += QLatin1String("<br/>") + file.note.toHtmlEscaped();
        }
        if (!file.lock.description.isEmpty()) {
            text += QLatin1String("<br/>") + file.lock.description.toHtmlEscaped();
        }
        return text;
    }
    case Qt::DisplayRole:
    case SortRole:
        break;
    default:
        return QVariant();
    }

    const bool sort = role == SortRole;
    switch (column) {
    case PathColumn:
        return entry.path;
    case ExtensionColumn: {
        const QString suffix = entry.path.endsWith(QLatin1Char('/')) ? QString() : QFileInfo(entry.path).suffix();
        return suffix.isEmpty() ? QString() : QLatin1Char('.') + suffix;
    }
    case StatusColumn:
        return GitStatus::stateText(entry);
    case AddedColumn:
        return sort || file.lines.added >= 0 ? QVariant(file.lines.added) : QVariant();
    case RemovedColumn:
        return sort || file.lines.removed >= 0 ? QVariant(file.lines.removed) : QVariant();
    case LockColumn:
        return file.lock.owner;
    case ModifiedColumn:
        readInfo(file);
        return sort ? QVariant(file.modified) : QVariant(file.modified.isValid() ? QLocale().toString(file.modified, QLocale::ShortFormat) : QString());
    case SizeColumn:
        readInfo(file);
        return sort ? QVariant(file.size) : QVariant(file.size >= 0 ? KFormat().formatByteSize(double(file.size)) : QString());
    default:
        return QVariant();
    }
}

bool GitFileModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    const File *found = file(index);
    if (!found || role != Qt::CheckStateRole || !m_checkable || found->locked) {
        return false;
    }
    // Partially checked (only the staged part) exists only for partly staged files.
    const auto state = Qt::CheckState(value.toInt());
    setCheckState(found->entry.path, state == Qt::PartiallyChecked && !offersPartialCheck(found->entry.path) ? Qt::Checked : state);
    return true;
}

QVariant GitFileModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal) {
        return QVariant();
    }
    if (role == Qt::TextAlignmentRole && (section == AddedColumn || section == RemovedColumn || section == SizeColumn)) {
        return QVariant(Qt::AlignRight | Qt::AlignVCenter);
    }
    if (role != Qt::DisplayRole) {
        return QVariant();
    }
    switch (section) {
    case PathColumn:
        return i18nc("@title:column", "Path");
    case ExtensionColumn:
        return i18nc("@title:column of a file name", "Extension");
    case StatusColumn:
        return i18nc("@title:column", "Status");
    case AddedColumn:
        return i18nc("@title:column", "Lines Added");
    case RemovedColumn:
        return i18nc("@title:column", "Lines Removed");
    case ModifiedColumn:
        return i18nc("@title:column", "Last Modified");
    case SizeColumn:
        return i18nc("@title:column", "Size");
    case LockColumn:
        return i18nc("@title:column who has locked a file", "LFS Lock Owner");
    default:
        return QVariant();
    }
}

Qt::ItemFlags GitFileModel::flags(const QModelIndex &index) const
{
    const File *found = file(index);
    if (!found) {
        return index.isValid() ? Qt::ItemIsEnabled : Qt::NoItemFlags;
    }
    Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemNeverHasChildren;
    if (m_checkable && !found->locked && index.column() == PathColumn) {
        flags |= Qt::ItemIsUserCheckable;
        if (offersPartialCheck(found->entry.path)) {
            flags |= Qt::ItemIsUserTristate; // Qt's order is the one of nextCheckState()
        }
    }
    return flags;
}

#include "moc_gitfilemodel.cpp"
