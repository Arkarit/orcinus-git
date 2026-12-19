/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "commitdialog.h"

#include "diffhighlighter.h"
#include "gitfilelist.h"
#include "gitoperations.h"
#include "gitsettings.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>

namespace
{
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

QLabel *createPlainLabel(const QString &objectName)
{
    auto *label = new QLabel;
    label->setObjectName(objectName);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    return label;
}
}

CommitDialog::CommitDialog(const QString &root, QWidget *parent, const QStringList &paths)
    : QDialog(parent)
    , m_repository(root)
    , m_chosen(paths)
{
    const GitStatus changes = m_repository.changes(GitRepository::NewFolders::WithFiles);
    m_pending = m_repository.pending();
    const QString branch = changes.branch().name;
    setWindowTitle(i18nc("@title:window", "Git Commit – %1", QDir(root).dirName()));

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(branch.isEmpty() ? i18nc("@label", "Not on a branch (detached HEAD)")
                                                  : i18nc("@label %1 is a branch name", "Commit to branch <b>%1</b>", branch.toHtmlEscaped())));

    auto *splitter = new QSplitter(Qt::Vertical);
    splitter->setChildrenCollapsible(false);
    auto *changesSplitter = new QSplitter(Qt::Horizontal);
    changesSplitter->setChildrenCollapsible(false);
    m_files = new GitFileList(GitFileList::Form::Full, QStringLiteral("gitCommitFiles"));
    m_files->setCheckable(true);
    m_files->setColumnShownByDefault(GitFileModel::ExtensionColumn, false); // the list is narrow
    changesSplitter->addWidget(m_files);
    m_diff = new QPlainTextEdit;
    m_diff->setObjectName(QStringLiteral("gitCommitDiff"));
    m_diff->setReadOnly(true);
    m_diff->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_diff->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_diff->setPlaceholderText(i18nc("@info:placeholder", "Choose a file to see its changes."));
    new DiffHighlighter(m_diff->document());
    changesSplitter->addWidget(m_diff);
    changesSplitter->setStretchFactor(0, 1);
    changesSplitter->setStretchFactor(1, 1);
    splitter->addWidget(changesSplitter);
    m_hidden = new QLabel;
    m_hidden->setObjectName(QStringLiteral("gitCommitHidden"));
    m_hidden->setTextInteractionFlags(Qt::TextBrowserInteraction);
    connect(m_hidden, &QLabel::linkActivated, this, [this]() {
        m_showAll = true;
        reload();
    });

    auto *messagePart = new QWidget;
    auto *messageLayout = new QVBoxLayout(messagePart);
    messageLayout->setContentsMargins(0, 0, 0, 0);
    messageLayout->addWidget(m_hidden);
    auto *messageLabel = new QLabel(i18nc("@label:textbox", "&Message:"));
    messageLayout->addWidget(messageLabel);
    m_message = new QPlainTextEdit;
    m_message->setObjectName(QStringLiteral("gitCommitMessage"));
    m_message->setTabChangesFocus(true);
    m_message->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    messageLabel->setBuddy(m_message);
    messageLayout->addWidget(m_message, 1);
    m_messageHint = createPlainLabel(QStringLiteral("gitCommitHint"));
    messageLayout->addWidget(m_messageHint);
    splitter->addWidget(messagePart);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);
    layout->addWidget(splitter, 1);

    m_amend = new QCheckBox(i18nc("@option:check", "&Amend the last commit"));
    m_amend->setToolTip(i18nc("@info:tooltip", "Replace the last commit by one with its changes, the chosen files and this message"));
    m_amend->setEnabled(!changes.branch().commit.isEmpty() && m_pending == GitRepository::Pending::None);
    layout->addWidget(m_amend);

    m_problem = createPlainLabel(QStringLiteral("gitCommitProblem"));
    m_problem->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_problem);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_buttons->button(QDialogButtonBox::Ok)->setText(i18nc("@action:button", "Commit"));
    m_buttons->button(QDialogButtonBox::Ok)->setIcon(QIcon::fromTheme(QStringLiteral("vcs-commit")));
    connect(m_buttons, &QDialogButtonBox::accepted, this, &CommitDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &CommitDialog::reject);
    layout->addWidget(m_buttons);

    m_entries = shownEntries(changes.sortedEntries());
    m_files->setFiles(root, m_entries);
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        setUpFile(entry, paths);
    }
    if (m_pending != GitRepository::Pending::None) {
        m_message->setPlainText(m_repository.preparedMessage());
    }

    connect(m_files->files(), &GitFileModel::checkStateChanged, this, [this](const QString &path) {
        update();
        if (path == m_files->currentPath()) {
            updateDiff(); // of the staged part, or of all changes
        }
    });
    connect(m_files, &GitFileList::currentPathChanged, this, &CommitDialog::updateDiff);
    // Files were added or ignored in the context menu.
    connect(GitOperations::instance(), &GitOperations::repositoryChanged, this, [this](const QString &changed) {
        if (changed == m_repository.root() && !m_commit.isRunning()) {
            reload();
        }
    });
    connect(m_message, &QPlainTextEdit::textChanged, this, [this]() {
        updateMessageHint();
        update();
    });
    connect(m_amend, &QCheckBox::toggled, this, &CommitDialog::toggleAmend);
    connect(&m_diffReader, &QFutureWatcher<QString>::finished, this, [this]() {
        if (m_diffOutdated) {
            updateDiff();
        } else {
            m_diff->setPlainText(m_diffReader.result());
        }
    });
    connect(&m_commit, &QFutureWatcher<QString>::finished, this, [this]() {
        committed(m_commit.result());
    });

    updateMessageHint();
    update();
    const QModelIndex group = m_files->model()->index(0, 0);
    m_files->setCurrentIndex(m_files->model()->index(0, 0, group));
    m_message->setFocus();
    resize(1050, 700);
}

CommitDialog::~CommitDialog()
{
    m_diffReader.disconnect(this);
    m_commit.disconnect(this);
}

void CommitDialog::commitIn(const QString &root, QWidget *parent, const QStringList &paths)
{
    if (root.isEmpty() || GitOperations::instance()->isRunning(root)) {
        return;
    }
    CommitDialog dialog(root, parent, paths);
    if (dialog.exec() == QDialog::Accepted) {
        GitOperations::instance()->notifyChanged(root, dialog.summary());
    }
}

void CommitDialog::setUpFile(const GitStatus::Entry &entry, const QStringList &chosen)
{
    GitFileModel *files = m_files->files();
    const bool pending = m_pending != GitRepository::Pending::None;
    Qt::CheckState state = Qt::Unchecked;
    if (isConflict(entry)) {
        files->setNote(entry.path, i18nc("@info:tooltip", "Check the file when you have resolved its conflicts."));
    } else if (entry.isPartlyStaged()) {
        state = Qt::PartiallyChecked;
        files->setNote(entry.path,
                       i18nc("@info:tooltip", "Partially checked: only the part shown on the right is committed. Checked: all changes of the file."));
    } else if (entry.staged || (!pending && !entry.untracked)) {
        state = Qt::Checked;
    }
    if (pending && entry.staged && !isConflict(entry)) {
        files->setLocked(entry.path, true);
        files->setNote(entry.path, i18nc("@info:tooltip", "Belongs to the operation in progress."));
    } else if (!chosen.isEmpty()) {
        // Opened for some files or folders: the others are there, but not checked.
        bool isChosen = false;
        bool isNamed = false;
        for (const QString &path : chosen) {
            isNamed = isNamed || path == entry.path;
            isChosen = isChosen || GitStatus::isBelow(entry.path, path);
        }
        if (!isChosen) {
            state = Qt::Unchecked;
        } else if (isNamed && entry.untracked) {
            state = Qt::Checked;
        }
    }
    files->setCheckState(entry.path, state);
}

QList<GitStatus::Entry> CommitDialog::shownEntries(const QList<GitStatus::Entry> &entries)
{
    const bool onlyChosen = !m_chosen.isEmpty() && GitSettings::instance()->commitOnlyChosen();
    const bool newShown = GitSettings::instance()->commitShowsNew();
    QList<GitStatus::Entry> shown;
    m_hiddenPaths.clear();
    for (const GitStatus::Entry &entry : entries) {
        const bool isChosen = std::any_of(m_chosen.cbegin(), m_chosen.cend(), [&entry](const QString &path) {
            return GitStatus::isBelow(entry.path, path);
        });
        // What may matter for this commit is always there: staged files, conflicts, a merge.
        const bool needed = m_showAll || isChosen || entry.staged || isConflict(entry) || m_pending != GitRepository::Pending::None;
        if (needed || (!onlyChosen && (newShown || !entry.untracked))) {
            shown.append(entry);
        } else {
            m_hiddenPaths.append(entry.path);
        }
    }
    const int hidden = int(m_hiddenPaths.size());
    m_hidden->setVisible(hidden > 0);
    m_hidden->setText(i18ncp("@info", "%1 more file is not shown.", "%1 more files are not shown.", hidden)
                      + QStringLiteral(" <a href=\"all\">%1</a>").arg(i18nc("@action link: show the files that are hidden", "Show all")));
    return shown;
}

void CommitDialog::reload()
{
    QHash<QString, std::pair<GitStatus::Entry, Qt::CheckState>> before;
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        before.insert(entry.path, {entry, checkState(entry.path)});
    }
    const QStringList hiddenBefore = m_hiddenPaths;
    const QList<GitStatus::Entry> entries = shownEntries(m_repository.changes(GitRepository::NewFolders::WithFiles).sortedEntries());
    m_entries = entries;
    m_files->setFiles(m_repository.root(), entries);
    for (const GitStatus::Entry &entry : entries) {
        // One that was hidden until now must not become part of the commit by itself.
        setUpFile(entry, hiddenBefore.contains(entry.path) ? m_chosen : QStringList());
        const auto known = before.constFind(entry.path);
        // What the user chose, unless the file became another kind of change, e.g. it was added.
        if (known != before.constEnd() && known->first.version == entry.version && !m_files->files()->isLocked(entry.path)
            && (known->second != Qt::PartiallyChecked || entry.isPartlyStaged())) {
            m_files->files()->setCheckState(entry.path, known->second);
        }
    }
    update();
    updateDiff();
}

const GitStatus::Entry *CommitDialog::entryOf(const QString &path) const
{
    return m_files->files()->entry(m_files->files()->indexOf(path));
}

QStringList CommitDialog::checkedPaths() const
{
    QStringList paths;
    for (const GitStatus::Entry &entry : m_entries) {
        if (checkState(entry.path) != Qt::Unchecked) {
            paths.append(entry.path);
        }
    }
    return paths;
}

Qt::CheckState CommitDialog::checkState(const QString &path) const
{
    return m_files->files()->checkState(path);
}

void CommitDialog::setCheckState(const QString &path, Qt::CheckState state)
{
    m_files->setCurrentPath(path);
    m_files->files()->setCheckState(path, state);
}

void CommitDialog::setMessage(const QString &message)
{
    m_message->setPlainText(message);
}

QString CommitDialog::message() const
{
    return m_message->toPlainText();
}

void CommitDialog::setAmend(bool amend)
{
    m_amend->setChecked(amend);
}

bool CommitDialog::canCommit() const
{
    return m_buttons->button(QDialogButtonBox::Ok)->isEnabled();
}

QString CommitDialog::problem() const
{
    return m_problem->text();
}

QString CommitDialog::diffText() const
{
    return m_diff->toPlainText();
}

QString CommitDialog::summary() const
{
    return m_summary;
}

void CommitDialog::toggleAmend(bool amend)
{
    if (amend) {
        m_messageBeforeAmend = message();
        if (m_messageBeforeAmend.trimmed().isEmpty()) {
            m_message->setPlainText(m_repository.lastMessage());
        }
    } else if (message() == m_repository.lastMessage()) {
        m_message->setPlainText(m_messageBeforeAmend);
    }
    update();
}

QString CommitDialog::obstacle() const
{
    if (m_pending == GitRepository::Pending::Rebase) {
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

bool CommitDialog::isFromIndex(const GitStatus::Entry &entry, Qt::CheckState state) const
{
    if (state == Qt::PartiallyChecked) {
        return true;
    }
    // Removed from git, but still on the disk (git rm --cached): naming the file would add it again.
    return state == Qt::Checked && entry.staged && entry.version == KVersionControlPlugin::RemovedVersion
        && QFileInfo::exists(QDir(m_repository.root()).filePath(entry.path));
}

void CommitDialog::update()
{
    QString text = obstacle();
    const bool possible = text.isEmpty();
    if (possible) {
        text = m_error;
    }
    if (possible && text.isEmpty() && m_amend->isChecked() && m_repository.isLastCommitPublished()) {
        text = i18nc("@info", "The last commit is already on a remote repository. After amending it, a normal push will be rejected.");
    }
    m_problem->setText(text);
    m_problem->setVisible(!text.isEmpty());

    const bool anything = !checkedPaths().isEmpty() || m_amend->isChecked() || m_pending != GitRepository::Pending::None;
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(possible && anything && !m_commit.isRunning() && !message().trimmed().isEmpty());
}

void CommitDialog::updateMessageHint()
{
    const QStringList lines = message().split(QLatin1Char('\n'));
    const int length = int(lines.constFirst().size());
    const int best = GitSettings::instance()->summaryLength();
    if (length > best) {
        m_messageHint->setText(i18nc("@info", "The first line is the summary: %1 characters, better at most %2.", length, best));
    } else if (lines.size() > 1 && !lines.at(1).trimmed().isEmpty()) {
        m_messageHint->setText(i18nc("@info", "Leave the second line empty: it separates the summary from the description."));
    } else {
        m_messageHint->setText(i18nc("@info", "First line: a short summary. Then an empty line and the description, if needed."));
    }
}

void CommitDialog::updateDiff()
{
    m_diffOutdated = m_diffReader.isRunning();
    if (m_diffOutdated) {
        return; // again when the reader is done
    }
    const QString path = m_files->currentPath();
    const GitStatus::Entry *current = entryOf(path);
    if (!current) {
        m_diff->clear();
        return;
    }
    const auto of = checkState(path) == Qt::PartiallyChecked ? GitRepository::DiffOf::Staged : GitRepository::DiffOf::WorkingTree;
    m_diffReader.setFuture(QtConcurrent::run([repository = m_repository, entry = *current, of]() {
        return repository.diff(entry, of);
    }));
}

void CommitDialog::setBusy(bool busy)
{
    m_files->setEnabled(!busy);
    m_message->setEnabled(!busy);
    m_amend->setEnabled(!busy && m_pending == GitRepository::Pending::None);
    m_buttons->setEnabled(!busy);
    if (busy) {
        setCursor(Qt::BusyCursor);
    } else {
        unsetCursor();
    }
}

void CommitDialog::accept()
{
    if (!canCommit() || m_commit.isRunning()) {
        return;
    }

    GitRepository::CommitRequest request;
    request.message = message();
    request.amend = m_amend->isChecked();
    request.wholeIndex = m_pending != GitRepository::Pending::None;
    int count = 0;
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        const Qt::CheckState state = checkState(entry.path);
        request.wholeIndex = request.wholeIndex || isFromIndex(entry, state);
        count += state == Qt::Unchecked ? 0 : 1;
    }
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        if (checkState(entry.path) != Qt::Checked) {
            continue;
        }
        if (isConflict(entry) && hasConflictMarkers(QDir(m_repository.root()).filePath(entry.path))) {
            m_error = i18nc("@info", "The file “%1” still contains conflict markers (<<<<<<<).", entry.path);
            update();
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
        if (!entry.originalPath.isEmpty() && !QFile::exists(QDir(m_repository.root()).filePath(entry.originalPath))) {
            request.paths.append(entry.originalPath); // otherwise its removal would stay staged
        }
        if (entry.untracked) {
            request.newFiles.append(entry.path);
        }
    }
    const QString name = QDir(m_repository.root()).dirName();
    m_summary = request.amend
        ? i18nc("@info:status %1 is the folder name of a repository", "Amended the last commit of %1.", name)
        : i18ncp("@info:status %2 is the folder name of a repository", "Committed %1 file to %2.", "Committed %1 files to %2.", count, name);

    m_error.clear();
    setBusy(true);
    // In a worker: hooks and signing may take their time.
    m_commit.setFuture(QtConcurrent::run([repository = m_repository, request]() {
        return repository.commit(request);
    }));
}

void CommitDialog::reject()
{
    if (!m_commit.isRunning()) {
        QDialog::reject();
    }
}

void CommitDialog::committed(const QString &error)
{
    setBusy(false);
    if (error.isEmpty()) {
        QDialog::accept();
        return;
    }
    m_error = i18nc("@info", "The commit failed:\n%1", error);
    update();
}

#include "moc_commitdialog.cpp"
