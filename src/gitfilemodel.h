/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITFILEMODEL_H
#define ORCINUSGIT_GITFILEMODEL_H

#include "gitrepository.h"
#include "gitstatus.h"

#include <QAbstractItemModel>
#include <QDateTime>
#include <QIcon>

/**
 * Changed files in groups (conflicts, modified, untracked), with the columns of TortoiseGit's
 * file list. See docs/design/01-file-list.md.
 */
class GitFileModel : public QAbstractItemModel
{
    Q_OBJECT

public:
    enum Column {
        PathColumn,
        ExtensionColumn,
        StatusColumn,
        AddedColumn,
        RemovedColumn,
        ModifiedColumn,
        SizeColumn,
        LockColumn, ///< the owner of the lock of Git LFS
        ColumnCount,
    };
    enum Group {
        ConflictGroup,
        ChangeGroup,
        NewGroup,
        IgnoredGroup,
        GroupCount,
    };
    enum Role {
        PathRole = Qt::UserRole, ///< relative to the root; empty for a group
        GroupRole, ///< also of a group
        SortRole,
    };

    explicit GitFileModel(QObject *parent = nullptr);
    ~GitFileModel() override;

    /// Files get check boxes. Set it before the first files.
    void setCheckable(bool checkable);
    bool isCheckable() const;
    /// Partly staged files can be partially checked (only the staged part); on by default.
    void setPartialCheckOffered(bool offered);
    /// @return Whether the file at @p path can be partially checked.
    bool offersPartialCheck(const QString &path) const;

    void setFiles(const QString &root, const QList<GitStatus::Entry> &files);
    void setLineCounts(const QHash<QString, GitRepository::LineCount> &counts);

    /// @return The lines of all files; unknown ones do not count.
    GitRepository::LineCount totalLines() const;

    /// @return The entry of a file, null for a group.
    const GitStatus::Entry *entry(const QModelIndex &index) const;
    QModelIndex indexOf(const QString &path) const;
    QStringList paths() const;

    Qt::CheckState checkState(const QString &path) const;
    void setCheckState(const QString &path, Qt::CheckState state);
    /// The state after a click: partly staged files go partially checked -> checked -> unchecked -> partially
    /// checked, the others checked <-> unchecked.
    Qt::CheckState nextCheckState(const QString &path) const;
    /// The user cannot change the check state.
    void setLocked(const QString &path, bool locked);
    bool isLocked(const QString &path) const;
    /// An explanation that is added to the tool tip.
    void setNote(const QString &path, const QString &note);
    struct Lock {
        QString owner; ///< empty without a lock
        QString description;
        bool ours = false;
    };
    void setLock(const QString &path, const Lock &lock);

    QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &index) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

Q_SIGNALS:
    void checkStateChanged(const QString &path);

private:
    struct File {
        GitStatus::Entry entry;
        GitRepository::LineCount lines;
        Qt::CheckState checkState = Qt::Unchecked;
        bool locked = false;
        QString note;
        Lock lock;
        // Read from the disk when they are shown.
        mutable bool infoRead = false;
        mutable QDateTime modified;
        mutable qint64 size = -1;
    };
    struct GroupFiles {
        Group group;
        QList<File> files;
    };

    const File *file(const QModelIndex &index) const;
    File *file(const QString &path);
    const File *file(const QString &path) const;
    void readInfo(const File &file) const;
    QVariant fileData(const File &file, Group group, int column, int role) const;
    QVariant groupData(const GroupFiles &group, int column, int role) const;

    QString m_root;
    QList<GroupFiles> m_groups; ///< only those with files
    QHash<QString, std::pair<int, int>> m_positions; ///< of each path: group row, file row
    bool m_checkable = false;
    bool m_partialCheckOffered = true;
};

#endif
