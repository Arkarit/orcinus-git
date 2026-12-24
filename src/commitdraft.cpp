/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "commitdraft.h"

#include "gitoperations.h"
#include "gitsettings.h"
#include "lfslocks.h"
#include "state.h"

#include <KLocalizedString>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QtConcurrent>

#include <algorithm>

namespace
{
constexpr int RecentMessageCount = 25;

bool isConflict(const GitStatus::Entry &entry)
{
    return entry.version == KVersionControlPlugin::ConflictingVersion;
}

bool hasConflictMarkers(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false; // deleted: resolved by removing it
    }
    while (!file.atEnd()) {
        const QByteArray line = file.readLine(4096);
        if (line.startsWith("<<<<<<< ") || line.startsWith(">>>>>>> ")) {
            return true;
        }
    }
    return false;
}

KConfigGroup messages()
{
    return stateGroup(QStringLiteral("Commit Messages"));
}

KConfigGroup recentMessagesGroup()
{
    return stateGroup(QStringLiteral("Recent Commit Messages"));
}
}

CommitDraft *CommitDraft::of(const QString &root)
{
    static QHash<QString, QPointer<CommitDraft>> drafts;
    QPointer<CommitDraft> &draft = drafts[root];
    if (!draft) {
        draft = new CommitDraft(root);
    }
    return draft;
}

CommitDraft::CommitDraft(const QString &root)
    : QObject(QCoreApplication::instance())
    , m_root(root)
    , m_message(messages().readEntry(root, QString()))
{
    m_monitor.setNewFolders(GitRepository::NewFolders::WithFiles);
    m_monitor.setCommitCount(GitSettings::instance()->commitCount());
    m_monitor.setRoot(root);
    connect(&m_monitor, &RepositoryMonitor::dataRead, this, &CommitDraft::apply);
    connect(&m_monitor, &RepositoryMonitor::updated, this, &CommitDraft::updated);
    connect(GitSettings::instance(), &GitSettings::changed, this, [this]() {
        m_monitor.setCommitCount(GitSettings::instance()->commitCount());
        m_monitor.update();
        Q_EMIT changed(); // e.g. the length of the first line
    });
    connect(LfsLocks::of(root), &LfsLocks::changed, this, &CommitDraft::changed);
    connect(GitOperations::instance(), &GitOperations::runningChanged, this, [this](const QString &changedRoot) {
        if (changedRoot == m_root) {
            Q_EMIT changed();
        }
    });

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1000);
    connect(&m_saveTimer, &QTimer::timeout, this, &CommitDraft::saveMessage);
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &CommitDraft::saveMessage);
    connect(&m_commit, &QFutureWatcher<QString>::finished, this, [this]() {
        finished(m_commit.result());
    });
}

CommitDraft::~CommitDraft()
{
    m_commit.disconnect(this);
}

QString CommitDraft::root() const
{
    return m_root;
}

void CommitDraft::setWatched(QObject *viewer, bool watched)
{
    if (watched == m_viewers.contains(viewer)) {
        return;
    }
    if (watched) {
        m_viewers.insert(viewer);
        connect(viewer, &QObject::destroyed, this, [this, viewer]() {
            m_viewers.remove(viewer);
            m_monitor.setActive(!m_viewers.isEmpty());
        });
    } else {
        m_viewers.remove(viewer);
        disconnect(viewer, &QObject::destroyed, this, nullptr);
    }
    if (m_viewers.isEmpty()) {
        m_monitor.setActive(false);
    } else if (watched) {
        m_monitor.setActive(true); // also reads the state for the second viewer
    }
}

void CommitDraft::readNow()
{
    apply(m_monitor.read());
}

void CommitDraft::update()
{
    m_monitor.update();
}

const RepositoryMonitor::Data &CommitDraft::data() const
{
    return m_data;
}

const QList<GitStatus::Entry> &CommitDraft::entries() const
{
    return m_entries;
}

const GitStatus::Entry *CommitDraft::entry(const QString &path) const
{
    const auto position = m_positions.constFind(path);
    return position == m_positions.constEnd() ? nullptr : &m_entries.at(*position);
}

void CommitDraft::apply(const RepositoryMonitor::Data &data)
{
    const QList<GitStatus::Entry> before = std::exchange(m_entries, data.status.sortedEntries());
    const QHash<QString, qsizetype> positionsBefore = std::exchange(m_positions, {});
    const QHash<QString, File> filesBefore = std::exchange(m_files, {});
    const bool first = !std::exchange(m_read, true);
    m_data = data;
    if (m_data.lastCommitPublished) {
        m_summary.clear(); // pushed: nothing left to offer
    }

    if (m_data.pending != GitRepository::Pending::None) {
        if (m_amend) {
            setAmend(false);
        }
        if (m_preparedMessage.isEmpty()) {
            m_preparedMessage = GitRepository(m_root).preparedMessage();
            if (m_message.trimmed().isEmpty()) {
                replaceMessage(m_preparedMessage);
            }
        }
    } else if (!m_preparedMessage.isEmpty()) {
        // The operation has ended, maybe it was aborted.
        if (m_message == m_preparedMessage) {
            replaceMessage(QString());
        }
        m_preparedMessage.clear();
    }

    QStringList newChanges;
    for (qsizetype i = 0; i < m_entries.size(); ++i) {
        const GitStatus::Entry &entry = m_entries.at(i);
        m_positions.insert(entry.path, i);
        File file = defaultFor(entry);
        const auto known = filesBefore.constFind(entry.path);
        if (known != filesBefore.constEnd()) {
            // What the user chose, unless the file became another kind of change, e.g. it was added.
            if (known->byUser && !file.locked && before.at(positionsBefore.value(entry.path)).version == entry.version
                && (known->state != Qt::PartiallyChecked || entry.isPartlyStaged())) {
                file.state = known->state;
                file.byUser = true;
            }
            if (m_newChanges.contains(entry.path) && file.state != Qt::Unchecked) {
                newChanges.append(entry.path);
            }
        } else if (!first && !file.locked && file.state != Qt::Unchecked && !m_message.trimmed().isEmpty()) {
            newChanges.append(entry.path);
        }
        m_files.insert(entry.path, file);
    }
    m_newChanges = newChanges;
    if (m_data.lockable && !m_viewers.isEmpty()) {
        LfsLocks::of(m_root)->refreshIfOld();
    }
    Q_EMIT filesRead();
    Q_EMIT changed();
}

CommitDraft::File CommitDraft::defaultFor(const GitStatus::Entry &entry) const
{
    const bool pending = m_data.pending != GitRepository::Pending::None;
    File file;
    if (isConflict(entry)) {
        file.note = i18nc("@info:tooltip", "Check the file when you have resolved its conflicts.");
    } else if (entry.isPartlyStaged()) {
        file.state = Qt::PartiallyChecked;
        file.note = i18nc("@info:tooltip",
                          "Partially checked: only the part shown in the diff is committed. Checked: all changes of the file. A click goes on to checked, "
                          "unchecked and back to partially checked.");
    } else if (entry.staged || (!pending && !entry.untracked)) {
        file.state = Qt::Checked;
    }
    if (pending && entry.staged && !isConflict(entry)) {
        file.locked = true;
        file.note = i18nc("@info:tooltip", "Belongs to the operation in progress.");
    } else if (!m_chosen.isEmpty()) {
        // Opened for some files or folders: the others are there, but not checked.
        bool isChosen = false;
        bool isNamed = false;
        for (const QString &path : m_chosen) {
            isNamed = isNamed || path == entry.path;
            isChosen = isChosen || GitStatus::isBelow(entry.path, path);
        }
        if (!isChosen) {
            file.state = Qt::Unchecked;
        } else if (isNamed && entry.untracked) {
            file.state = Qt::Checked;
        }
    }
    return file;
}

Qt::CheckState CommitDraft::checkState(const QString &path) const
{
    return m_files.value(path).state;
}

void CommitDraft::setCheckState(const QString &path, Qt::CheckState state)
{
    if (!isLocked(path)) {
        setState(path, state, true);
    }
}

void CommitDraft::setState(const QString &path, Qt::CheckState state, bool byUser)
{
    const auto file = m_files.find(path);
    if (file == m_files.end() || file->state == state) {
        return;
    }
    file->state = state;
    file->byUser = byUser;
    if (state == Qt::Unchecked) {
        m_newChanges.removeAll(path);
    }
    m_error.clear();
    Q_EMIT checkStateChanged(path);
    Q_EMIT changed();
}

bool CommitDraft::isLocked(const QString &path) const
{
    return m_files.value(path).locked;
}

QString CommitDraft::note(const QString &path) const
{
    return m_files.value(path).note;
}

QStringList CommitDraft::checkedPaths() const
{
    QStringList paths;
    for (const GitStatus::Entry &entry : m_entries) {
        if (checkState(entry.path) != Qt::Unchecked) {
            paths.append(entry.path);
        }
    }
    return paths;
}

void CommitDraft::choose(const QStringList &paths)
{
    if (paths.isEmpty() && m_chosen.isEmpty()) {
        return;
    }
    m_chosen = paths;
    m_newChanges.clear();
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        m_files.insert(entry.path, defaultFor(entry));
        Q_EMIT checkStateChanged(entry.path);
    }
    Q_EMIT changed();
}

QStringList CommitDraft::chosen() const
{
    return m_chosen;
}

QStringList CommitDraft::newChanges() const
{
    return m_newChanges;
}

void CommitDraft::uncheckNewChanges()
{
    const QStringList paths = m_newChanges;
    for (const QString &path : paths) {
        setCheckState(path, Qt::Unchecked);
    }
}

QString CommitDraft::message() const
{
    return m_message;
}

void CommitDraft::setMessage(const QString &message)
{
    if (message == m_message) {
        return;
    }
    if (!message.isEmpty()) {
        m_summary.clear();
    }
    replaceMessage(message);
    if (message.trimmed().isEmpty()) {
        m_newChanges.clear();
    }
    Q_EMIT changed();
}

void CommitDraft::replaceMessage(const QString &message)
{
    m_message = message;
    m_saveTimer.start();
    Q_EMIT messageChanged();
}

void CommitDraft::saveMessage()
{
    m_saveTimer.stop();
    // The message of the last commit, loaded to amend it, is not one the user has begun.
    const QString message = m_amend ? m_messageBeforeAmend : m_message;
    KConfigGroup group = messages();
    if (message == group.readEntry(m_root, QString())) {
        return;
    }
    if (message.trimmed().isEmpty() || message == m_preparedMessage) {
        group.deleteEntry(m_root);
    } else {
        group.writeEntry(m_root, message);
    }
    group.sync();
}

QStringList CommitDraft::recentMessages() const
{
    return recentMessagesGroup().readEntry(m_root, QStringList());
}

bool CommitDraft::canAmend() const
{
    return !m_data.status.branch().commit.isEmpty() && m_data.pending == GitRepository::Pending::None;
}

bool CommitDraft::amend() const
{
    return m_amend;
}

void CommitDraft::setAmend(bool amend)
{
    if (amend == m_amend || (amend && !canAmend())) {
        return;
    }
    if (amend) {
        m_messageBeforeAmend = m_message;
        m_amend = true;
        if (m_message.trimmed().isEmpty()) {
            replaceMessage(GitRepository(m_root).lastMessage());
        }
    } else {
        m_amend = false;
        if (m_message == GitRepository(m_root).lastMessage()) {
            replaceMessage(m_messageBeforeAmend);
        }
    }
    Q_EMIT changed();
}

QString CommitDraft::obstacle() const
{
    if (m_data.pending == GitRepository::Pending::Rebase) {
        return i18nc("@info", "A rebase is in progress. Finish it in a terminal (git rebase --continue or --abort).");
    }
    QString fromIndex;
    QString leftOut;
    for (const GitStatus::Entry &entry : m_entries) {
        const Qt::CheckState state = checkState(entry.path);
        if (isConflict(entry) && state == Qt::Unchecked) {
            return i18nc("@info", "Resolve the conflicts first, then check these files.");
        }
        if (isFromIndex(entry, state)) {
            fromIndex = entry.path;
        }
        if (entry.staged && state == Qt::Unchecked) {
            leftOut = entry.path;
        }
    }
    if (!fromIndex.isEmpty() && !leftOut.isEmpty()) {
        // Git can commit all that is staged, or whole files.
        return i18nc("@info", "“%1” can only be committed like this together with “%2”. Check that file as well.", fromIndex, leftOut);
    }
    return QString();
}

bool CommitDraft::isFromIndex(const GitStatus::Entry &entry, Qt::CheckState state) const
{
    if (state == Qt::PartiallyChecked) {
        return true;
    }
    // Removed from git, but still on the disk (git rm --cached): naming the file would add it again.
    return state == Qt::Checked && entry.staged && entry.version == KVersionControlPlugin::RemovedVersion
        && QFileInfo::exists(QDir(m_root).filePath(entry.path));
}

QString CommitDraft::problem() const
{
    const QString text = obstacle();
    if (!text.isEmpty()) {
        return text;
    }
    if (!m_error.isEmpty()) {
        return m_error;
    }
    if (m_amend && m_data.lastCommitPublished) {
        return i18nc("@info", "The last commit is already on a remote repository. After amending it, a normal push will be rejected.");
    }
    return QString();
}

bool CommitDraft::problemIsError() const
{
    return obstacle().isEmpty() && !m_error.isEmpty();
}

QString CommitDraft::lfsProblem() const
{
    if (m_data.lfs.state == GitRepository::LfsState::Working) {
        return QString();
    }
    for (const QString &path : m_data.lfs.paths) {
        if (checkState(path) != Qt::Unchecked) {
            return GitRepository(m_root).lfsProblem(path, m_data.lfs.state);
        }
    }
    return QString();
}

QString CommitDraft::lfsHint() const
{
    const LfsLocks *locks = LfsLocks::of(m_root);
    const QList<GitRepository::LfsLock> all = locks->locks();
    for (const GitRepository::LfsLock &lock : all) {
        if (!lock.ours && checkState(lock.path) != Qt::Unchecked) {
            return i18nc("@info %1 is a file, %2 e.g. 'Locked by Kim since 19.12.2026'",
                         "“%1”: %2. The server may refuse to push changes of this file.",
                         lock.path,
                         locks->description(lock.path));
        }
    }
    const bool any = std::any_of(m_data.lfs.paths.cbegin(), m_data.lfs.paths.cend(), [this](const QString &path) {
        return checkState(path) != Qt::Unchecked;
    });
    if (!any) {
        return QString();
    }
    const QString attributes = QStringLiteral(".gitattributes");
    if (entry(attributes) && checkState(attributes) == Qt::Unchecked) {
        return i18nc("@info", "The rules for Git LFS in .gitattributes have changed, but are not part of this commit. Check this file as well.");
    }
    // A missing one is installed by Git LFS itself with the first file.
    return m_data.lfs.hook == GitRepository::LfsHook::Foreign ? GitRepository(m_root).foreignHookText() : QString();
}

QStringList CommitDraft::largeFiles() const
{
    const qint64 limit = qint64(GitSettings::instance()->largeFileSize()) * 1024 * 1024;
    QStringList files;
    if (limit == 0) {
        return files;
    }
    for (auto file = m_data.largeFiles.cbegin(); file != m_data.largeFiles.cend(); ++file) {
        if (file.value() >= limit && checkState(file.key()) != Qt::Unchecked) {
            files.append(file.key());
        }
    }
    std::sort(files.begin(), files.end(), [this](const QString &a, const QString &b) {
        const qint64 sizeA = m_data.largeFiles.value(a);
        const qint64 sizeB = m_data.largeFiles.value(b);
        return sizeA != sizeB ? sizeA > sizeB : a < b;
    });
    return files;
}

QString CommitDraft::largeFile() const
{
    return largeFiles().value(0);
}

QString CommitDraft::largeFileHint() const
{
    const QStringList files = largeFiles();
    if (files.isEmpty()) {
        return QString();
    }
    QString text = i18nc("@info %1 is a file, %2 its size",
                         "“%1” (%2) would be stored in git itself. It stays in the history for good, and many servers refuse large files.",
                         files.constFirst(),
                         QLocale().formattedDataSize(m_data.largeFiles.value(files.constFirst())));
    if (files.size() > 1) {
        text += QLatin1Char(' ') + i18ncp("@info", "The same goes for %1 more file.", "The same goes for %1 more files.", int(files.size() - 1));
    }
    if (!m_data.lfsInstalled) {
        text += QLatin1Char(' ') + i18nc("@info", "Git LFS is made for such files. It comes with the package “git-lfs”.");
    }
    return text;
}

bool CommitDraft::canStoreInLfs() const
{
    return m_data.lfsInstalled && !isCommitting() && !GitOperations::instance()->isRunning(m_root);
}

void CommitDraft::storeLargeFileInLfs()
{
    const QString path = largeFile();
    if (path.isEmpty() || !canStoreInLfs()) {
        return;
    }
    const QString error = GitRepository(m_root).storeInLfs(path); // adds a new .gitattributes
    readNow();
    // Without the rule in the same commit the file would be a riddle for everybody else.
    setCheckState(QStringLiteral(".gitattributes"), Qt::Checked);
    Q_EMIT filesRead(); // a checked file is always shown
    m_error = lfsHint().isEmpty() ? error : QString(); // not twice
    Q_EMIT changed();
}

bool CommitDraft::canSetUpLfs() const
{
    return m_data.lfs.state == GitRepository::LfsState::NotSetUp && !isCommitting();
}

void CommitDraft::setUpLfs()
{
    const QString error = GitRepository(m_root).setUpLfs();
    readNow();
    m_error = lfsHint().isEmpty() ? error : QString(); // not twice
    Q_EMIT changed();
}

bool CommitDraft::canCommit() const
{
    const bool anything = m_amend || m_data.pending != GitRepository::Pending::None || !checkedPaths().isEmpty();
    return anything && !isCommitting() && !m_message.trimmed().isEmpty() && !GitOperations::instance()->isRunning(m_root) && obstacle().isEmpty()
        && lfsProblem().isEmpty();
}

bool CommitDraft::isCommitting() const
{
    return m_commit.isRunning();
}

QString CommitDraft::summary() const
{
    return m_summary;
}

void CommitDraft::commit()
{
    if (!canCommit()) {
        return;
    }
    GitRepository::CommitRequest request;
    request.message = m_message;
    request.amend = m_amend;
    request.wholeIndex = m_data.pending != GitRepository::Pending::None;
    m_committing = checkedPaths();
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        request.wholeIndex = request.wholeIndex || isFromIndex(entry, checkState(entry.path));
    }
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        if (checkState(entry.path) != Qt::Checked) {
            continue;
        }
        if (isConflict(entry) && hasConflictMarkers(QDir(m_root).filePath(entry.path))) {
            m_error = i18nc("@info", "The file “%1” still contains conflict markers (<<<<<<<).", entry.path);
            Q_EMIT changed();
            return;
        }
        if (request.wholeIndex) {
            // The others are staged completely, and git does not find a deleted one any more.
            if (entry.unstaged || entry.untracked) {
                request.paths.append(entry.path);
            }
            continue;
        }
        request.paths.append(entry.path);
        if (!entry.originalPath.isEmpty() && !QFile::exists(QDir(m_root).filePath(entry.originalPath))) {
            request.paths.append(entry.originalPath); // otherwise its removal would stay staged
        }
        if (entry.untracked) {
            request.newFiles.append(entry.path);
        }
    }
    const QString name = QDir(m_root).dirName();
    m_summaryOfCommit = request.amend
        ? i18nc("@info:status %1 is the folder name of a repository", "Amended the last commit of %1.", name)
        : i18ncp("@info:status %2 is the folder name of a repository", "Committed %1 file to %2.", "Committed %1 files to %2.", int(m_committing.size()), name);

    m_error.clear();
    m_summary.clear();
    // In a worker: hooks and signing may take their time.
    m_commit.setFuture(QtConcurrent::run([root = m_root, request]() {
        return GitRepository(root).commit(request);
    }));
    Q_EMIT changed();
}

void CommitDraft::finished(const QString &error)
{
    if (!error.isEmpty()) {
        m_error = i18nc("@info", "The commit failed:\n%1", error);
        Q_EMIT changed();
        Q_EMIT commitFailed(error);
        return;
    }
    QStringList recent = recentMessages();
    recent.removeAll(m_message);
    recent.prepend(m_message);
    recentMessagesGroup().writeEntry(m_root, recent.mid(0, RecentMessageCount));

    // The next commit starts anew, but what the user has left out stays left out.
    for (const QString &path : std::as_const(m_committing)) {
        if (const auto file = m_files.find(path); file != m_files.end()) {
            file->byUser = false;
        }
    }
    m_committing.clear();
    m_chosen.clear();
    m_newChanges.clear();
    m_amend = false;
    m_messageBeforeAmend.clear();
    m_preparedMessage.clear();
    m_summary = m_summaryOfCommit;
    replaceMessage(QString());
    saveMessage();
    Q_EMIT changed();
    Q_EMIT committed(m_summary);
    GitOperations::instance()->notifyChanged(m_root, m_summary);
}

#include "moc_commitdraft.cpp"
