/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "commitdialog.h"

#include "diffhighlighter.h"
#include "gitoperations.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QVBoxLayout>
#include <QtConcurrent>

namespace
{
constexpr int SummaryLength = 72;

QString stateText(const GitStatus::Entry &entry)
{
    switch (entry.version) {
    case KVersionControlPlugin::UnversionedVersion:
        return i18nc("@item:intable git file state", "new");
    case KVersionControlPlugin::AddedVersion:
        return i18nc("@item:intable git file state", "added");
    case KVersionControlPlugin::RemovedVersion:
    case KVersionControlPlugin::MissingVersion:
        return i18nc("@item:intable git file state", "deleted");
    case KVersionControlPlugin::ConflictingVersion:
        return i18nc("@item:intable git file state", "conflict");
    default:
        break;
    }
    if (!entry.originalPath.isEmpty()) {
        return i18nc("@item:intable git file state", "renamed from %1", entry.originalPath);
    }
    if (entry.staged && entry.unstaged) {
        return i18nc("@item:intable git file state", "partly staged");
    }
    return i18nc("@item:intable git file state", "modified");
}

bool isConflict(const GitStatus::Entry &entry)
{
    return entry.version == KVersionControlPlugin::ConflictingVersion;
}

bool isPartlyStaged(const GitStatus::Entry &entry)
{
    return entry.staged && entry.unstaged && !isConflict(entry);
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

CommitDialog::CommitDialog(const QString &root, QWidget *parent)
    : QDialog(parent)
    , m_repository(root)
{
    const GitStatus changes = m_repository.changes(GitRepository::NewFolders::WithFiles);
    m_entries = changes.sortedEntries();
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
    m_files = new QListWidget;
    m_files->setObjectName(QStringLiteral("gitCommitFiles"));
    m_files->setTextElideMode(Qt::ElideMiddle);
    changesSplitter->addWidget(m_files);
    m_diff = new QPlainTextEdit;
    m_diff->setObjectName(QStringLiteral("gitCommitDiff"));
    m_diff->setReadOnly(true);
    m_diff->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_diff->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_diff->setPlaceholderText(i18nc("@info:placeholder", "Choose a file to see its changes."));
    new DiffHighlighter(m_diff->document());
    changesSplitter->addWidget(m_diff);
    changesSplitter->setStretchFactor(0, 2);
    changesSplitter->setStretchFactor(1, 3);
    splitter->addWidget(changesSplitter);

    auto *messagePart = new QWidget;
    auto *messageLayout = new QVBoxLayout(messagePart);
    messageLayout->setContentsMargins(0, 0, 0, 0);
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

    addFiles();
    if (m_pending != GitRepository::Pending::None) {
        m_message->setPlainText(m_repository.preparedMessage());
    }

    connect(m_files, &QListWidget::itemChanged, this, [this](const QListWidgetItem *item) {
        update();
        if (item == m_files->currentItem()) {
            updateDiff(); // of the staged part, or of all changes
        }
    });
    connect(m_files, &QListWidget::currentItemChanged, this, &CommitDialog::updateDiff);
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
    if (m_files->count() > 0) {
        m_files->setCurrentRow(0);
    }
    m_message->setFocus();
    resize(900, 650);
}

CommitDialog::~CommitDialog()
{
    m_diffReader.disconnect(this);
    m_commit.disconnect(this);
}

void CommitDialog::commitIn(const QString &root, QWidget *parent)
{
    if (root.isEmpty() || GitOperations::instance()->isRunning(root)) {
        return;
    }
    CommitDialog dialog(root, parent);
    if (dialog.exec() == QDialog::Accepted) {
        GitOperations::instance()->notifyChanged(root, dialog.summary());
    }
}

void CommitDialog::addFiles()
{
    const bool anyStaged = std::any_of(m_entries.cbegin(), m_entries.cend(), [](const GitStatus::Entry &entry) {
        return entry.staged;
    });
    const bool pending = m_pending != GitRepository::Pending::None;
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        auto *item = new QListWidgetItem(QStringLiteral("%1   (%2)").arg(entry.path, stateText(entry)), m_files);
        Qt::CheckState state = Qt::Unchecked;
        if (isConflict(entry)) {
            item->setToolTip(i18nc("@info:tooltip", "Check the file when you have resolved its conflicts."));
        } else if (isPartlyStaged(entry)) {
            state = Qt::PartiallyChecked;
            item->setFlags(item->flags() | Qt::ItemIsUserTristate);
            item->setToolTip(i18nc("@info:tooltip", "Partially checked: only the staged changes are committed. Checked: all changes of the file."));
        } else if (entry.staged || (!anyStaged && !pending && !entry.untracked)) {
            state = Qt::Checked;
        }
        if (pending && entry.staged && !isConflict(entry)) {
            item->setFlags(item->flags() & ~(Qt::ItemIsUserCheckable | Qt::ItemIsUserTristate));
            item->setToolTip(i18nc("@info:tooltip", "Belongs to the operation in progress."));
        }
        item->setCheckState(state);
    }
}

const GitStatus::Entry &CommitDialog::entryOf(const QListWidgetItem *item) const
{
    return m_entries.at(m_files->row(item));
}

QListWidgetItem *CommitDialog::itemOf(const QString &path) const
{
    for (int i = 0; i < m_files->count(); ++i) {
        if (m_entries.at(i).path == path) {
            return m_files->item(i);
        }
    }
    return nullptr;
}

QStringList CommitDialog::checkedPaths() const
{
    QStringList paths;
    for (int i = 0; i < m_files->count(); ++i) {
        if (m_files->item(i)->checkState() != Qt::Unchecked) {
            paths.append(m_entries.at(i).path);
        }
    }
    return paths;
}

Qt::CheckState CommitDialog::checkState(const QString &path) const
{
    const QListWidgetItem *item = itemOf(path);
    return item ? item->checkState() : Qt::Unchecked;
}

void CommitDialog::setCheckState(const QString &path, Qt::CheckState state)
{
    if (QListWidgetItem *item = itemOf(path)) {
        m_files->setCurrentItem(item);
        item->setCheckState(state);
    }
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
    bool partly = false;
    bool stagedLeftOut = false;
    for (int i = 0; i < m_files->count(); ++i) {
        const GitStatus::Entry &entry = m_entries.at(i);
        const Qt::CheckState state = m_files->item(i)->checkState();
        if (isConflict(entry) && state == Qt::Unchecked) {
            return i18nc("@info", "Resolve the conflicts first, then check these files.");
        }
        partly = partly || state == Qt::PartiallyChecked;
        stagedLeftOut = stagedLeftOut || (entry.staged && state == Qt::Unchecked);
    }
    if (partly && stagedLeftOut) {
        // Git can commit all that is staged, or whole files.
        return i18nc("@info", "To commit only the staged part of a file, the other staged files have to be part of the commit as well.");
    }
    return QString();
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
    if (length > SummaryLength) {
        m_messageHint->setText(i18nc("@info", "The first line is the summary: %1 characters, better at most %2.", length, SummaryLength));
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
    const QListWidgetItem *item = m_files->currentItem();
    if (!item) {
        m_diff->clear();
        return;
    }
    const auto of = item->checkState() == Qt::PartiallyChecked ? GitRepository::DiffOf::Staged : GitRepository::DiffOf::WorkingTree;
    m_diffReader.setFuture(QtConcurrent::run([repository = m_repository, entry = entryOf(item), of]() {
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
    for (int i = 0; i < m_files->count(); ++i) {
        const Qt::CheckState state = m_files->item(i)->checkState();
        request.wholeIndex = request.wholeIndex || state == Qt::PartiallyChecked;
        count += state == Qt::Unchecked ? 0 : 1;
    }
    for (int i = 0; i < m_files->count(); ++i) {
        const GitStatus::Entry &entry = m_entries.at(i);
        if (m_files->item(i)->checkState() != Qt::Checked) {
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
