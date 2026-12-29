/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "commitwidgets.h"

#include "gitwindowextension.h"

#include "commitdraft.h"
#include "diffhighlighter.h"
#include "gitpush.h"
#include "gitsettings.h"

#include <Orcinus/WindowContext>

#include <KLocalizedString>
#include <KMessageWidget>

#include <QAction>
#include <QCheckBox>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QToolButton>
#include <QtConcurrent>

#include <algorithm>

CommitFileList::CommitFileList(Form form, const QString &name, QWidget *parent)
    : GitFileList(form, name, parent)
{
    setCheckable(true);
    connect(files(), &GitFileModel::checkStateChanged, this, [this](const QString &path) {
        if (m_draft) {
            m_draft->setCheckState(path, files()->checkState(path));
        }
    });
}

CommitFileList::~CommitFileList() = default;

void CommitFileList::setDraft(CommitDraft *draft)
{
    if (m_draft) {
        m_draft->disconnect(this);
    }
    m_draft = draft;
    clear();
    if (!draft) {
        return;
    }
    connect(draft, &CommitDraft::filesRead, this, &CommitFileList::showFiles);
    connect(draft, &CommitDraft::checkStateChanged, this, [this](const QString &path) {
        files()->setCheckState(path, m_draft->checkState(path));
    });
    if (!draft->entries().isEmpty()) {
        showFiles();
    }
}

void CommitFileList::setShown(const std::function<bool(const GitStatus::Entry &)> &shown)
{
    m_shown = shown;
}

void CommitFileList::showFiles()
{
    if (!m_draft) {
        return;
    }
    QList<GitStatus::Entry> shown;
    for (const GitStatus::Entry &entry : m_draft->entries()) {
        if (!m_shown || m_shown(entry)) {
            shown.append(entry);
        }
    }
    setFiles(m_draft->root(), shown);
    {
        const QSignalBlocker blocker(files());
        for (const GitStatus::Entry &entry : std::as_const(shown)) {
            files()->setCheckState(entry.path, m_draft->checkState(entry.path));
            files()->setLocked(entry.path, m_draft->isLocked(entry.path));
            files()->setNote(entry.path, m_draft->note(entry.path));
        }
    }
    viewport()->update();
    Q_EMIT filesShown();
}

QLabel *CommitFileList::createCheckLinks(QWidget *parent)
{
    // The groups of TortoiseGit, as links.
    const std::pair<const char *, QString> kinds[] = {{"all", i18nc("@action link: check these files", "All")},
                                                      {"none", i18nc("@action link: check these files", "None")},
                                                      {"versioned", i18nc("@action link: check these files", "Versioned")},
                                                      {"new", i18nc("@action link: check these files", "Untracked")},
                                                      {"added", i18nc("@action link: check these files", "Added")},
                                                      {"deleted", i18nc("@action link: check these files", "Deleted")},
                                                      {"modified", i18nc("@action link: check these files", "Modified")}};
    QString links;
    for (const auto &[kind, text] : kinds) {
        links += QStringLiteral(" &nbsp;<a href=\"%1\">%2</a>").arg(QLatin1String(kind), text.toHtmlEscaped());
    }
    auto *checkLinks = new QLabel(i18nc("@label followed by links: All, None…", "Check:").toHtmlEscaped() + links, parent);
    checkLinks->setObjectName(QStringLiteral("gitCommitCheck"));
    checkLinks->setTextInteractionFlags(Qt::TextBrowserInteraction);
    checkLinks->setWordWrap(true);
    connect(checkLinks, &QLabel::linkActivated, this, &CommitFileList::check);
    return checkLinks;
}

void CommitFileList::check(const QString &kind)
{
    if (!m_draft) {
        return;
    }
    const QList<GitStatus::Entry> entries = m_draft->entries();
    for (const GitStatus::Entry &entry : entries) {
        const bool conflict = entry.version == KVersionControlPlugin::ConflictingVersion;
        const bool added = entry.version == KVersionControlPlugin::AddedVersion;
        const bool deleted = entry.version == KVersionControlPlugin::RemovedVersion;
        // Not those the user does not see, and no conflicts: checking them says
        // that they are resolved.
        if (!files()->indexOf(entry.path).isValid() || (conflict && kind != QLatin1String("none"))) {
            continue;
        }
        const bool checked = kind == QLatin1String("all") || (kind == QLatin1String("versioned") && !entry.untracked)
            || (kind == QLatin1String("new") && entry.untracked) || (kind == QLatin1String("added") && added) || (kind == QLatin1String("deleted") && deleted)
            || (kind == QLatin1String("modified") && !entry.untracked && !added && !deleted);
        m_draft->setCheckState(entry.path, checked ? Qt::Checked : Qt::Unchecked);
    }
}

CommitDiffView::CommitDiffView(QWidget *parent)
    : QPlainTextEdit(parent)
{
    setReadOnly(true);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    setPlaceholderText(i18nc("@info:placeholder", "Choose a file to see its changes."));
    new DiffHighlighter(document());
    connect(&m_reader, &QFutureWatcher<QString>::finished, this, [this]() {
        if (m_outdated) {
            update();
            return;
        }
        const QString text = m_reader.result();
        if (text == toPlainText()) {
            return;
        }
        // The same file again: it stays where it is.
        const QString shown = m_commit + QLatin1Char(':') + m_path;
        const int position = m_shownPath == shown ? verticalScrollBar()->value() : 0;
        m_shownPath = shown;
        setPlainText(text);
        verticalScrollBar()->setValue(position);
    });
}

CommitDiffView::~CommitDiffView()
{
    m_reader.disconnect(this);
}

void CommitDiffView::setDraft(CommitDraft *draft)
{
    if (m_draft) {
        m_draft->disconnect(this);
    }
    m_draft = draft;
    m_path.clear();
    update();
    if (draft) {
        connect(draft, &CommitDraft::filesRead, this, &CommitDiffView::update);
        connect(draft, &CommitDraft::checkStateChanged, this, [this](const QString &path) {
            if (path == m_path) {
                update(); // of the staged part, or of all changes
            }
        });
    }
}

void CommitDiffView::setEntries(const QString &root, const QList<GitStatus::Entry> &entries)
{
    m_root = root;
    m_entries = entries;
    m_commit.clear();
    update();
}

void CommitDiffView::setCommit(const QString &root, const QString &hash, const QList<GitStatus::Entry> &entries, const QString &path)
{
    m_root = root;
    m_entries = entries;
    m_commit = hash;
    m_path = path;
    update();
}

void CommitDiffView::setPath(const QString &path)
{
    if (path != m_path) {
        m_path = path;
        update();
    }
}

QString CommitDiffView::path() const
{
    return m_path;
}

void CommitDiffView::showEvent(QShowEvent *event)
{
    QPlainTextEdit::showEvent(event);
    update();
}

void CommitDiffView::update()
{
    if (!isVisible()) {
        return; // see showEvent()
    }
    m_outdated = m_reader.isRunning();
    if (m_outdated) {
        return; // again when the reader is done
    }
    const GitStatus::Entry *entry = nullptr;
    if (m_draft) {
        entry = m_draft->entry(m_path);
    } else {
        const auto found = std::find_if(m_entries.cbegin(), m_entries.cend(), [this](const GitStatus::Entry &candidate) {
            return candidate.path == m_path;
        });
        entry = found != m_entries.cend() ? &*found : nullptr;
    }
    if (!entry) {
        clear();
        m_shownPath.clear();
        return;
    }
    if (!m_draft && !m_commit.isEmpty()) {
        m_reader.setFuture(QtConcurrent::run([root = m_root, hash = m_commit, entry = *entry]() {
            return GitRepository(root).diffOfCommit(hash, entry);
        }));
        return;
    }
    const auto of = m_draft && m_draft->checkState(m_path) == Qt::PartiallyChecked ? GitRepository::DiffOf::Staged : GitRepository::DiffOf::WorkingTree;
    m_reader.setFuture(QtConcurrent::run([root = m_draft ? m_draft->root() : m_root, entry = *entry, of]() {
        return GitRepository(root).diff(entry, of);
    }));
}

CommitControls::CommitControls(QWidget *parent, bool stayOffered)
    : QObject(parent)
    , message(new QPlainTextEdit(parent))
    , hint(new QLabel(parent))
    , length(new QLabel(parent))
    , amend(new QCheckBox(parent))
    , recent(new QToolButton(parent))
    , suggest(new QToolButton(parent))
    , commit(new QToolButton(parent))
    , problem(new KMessageWidget(parent))
    , lfs(new KMessageWidget(parent))
    , news(new QLabel(parent))
    , done(new QLabel(parent))
{
    message->setObjectName(QStringLiteral("gitCommitMessage"));
    message->setAccessibleName(i18nc("@label:textbox", "Message"));
    message->setPlaceholderText(i18nc("@info:placeholder", "Message: a short summary, an empty line, the description"));
    message->setTabChangesFocus(true);
    message->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    message->installEventFilter(this);
    connect(message, &QPlainTextEdit::textChanged, this, [this]() {
        if (m_draft) {
            m_draft->setMessage(message->toPlainText());
        }
        updateMessage();
    });

    hint->setObjectName(QStringLiteral("gitCommitHint"));
    hint->setWordWrap(true);
    hint->setTextFormat(Qt::PlainText);
    problem->setObjectName(QStringLiteral("gitCommitProblem"));
    problem->setCloseButtonVisible(false);
    problem->setWordWrap(true);
    problem->setTextFormat(Qt::PlainText);
    lfs->setObjectName(QStringLiteral("gitCommitLfs"));
    lfs->setMessageType(KMessageWidget::Warning);
    lfs->setCloseButtonVisible(false);
    lfs->setWordWrap(true);
    lfs->setTextFormat(Qt::PlainText);
    m_setUpLfs = new QAction(i18nc("@action:button", "Set Up LFS"), this);
    m_setUpLfs->setObjectName(QStringLiteral("gitSetUpLfs"));
    connect(m_setUpLfs, &QAction::triggered, this, [this]() {
        if (m_draft) {
            m_draft->setUpLfs();
        }
    });
    m_storeInLfs = new QAction(this);
    m_storeInLfs->setObjectName(QStringLiteral("gitStoreInLfs"));
    m_storeInLfs->setToolTip(i18nc("@info:tooltip",
                                   "Adds a rule to .gitattributes. Files of this type that are versioned already count as changed then, "
                                   "and move to Git LFS when they are committed. The history keeps its size."));
    connect(m_storeInLfs, &QAction::triggered, this, [this]() {
        if (m_draft) {
            m_draft->storeLargeFileInLfs();
        }
    });
    length->setObjectName(QStringLiteral("gitCommitLength"));
    length->setToolTip(i18nc("@info:tooltip", "Length of the first line, and how long it should be at most"));
    news->setObjectName(QStringLiteral("gitCommitNews"));
    done->setObjectName(QStringLiteral("gitCommitDone"));
    for (QLabel *label : {news, done}) {
        label->setWordWrap(true);
        label->setTextInteractionFlags(Qt::TextBrowserInteraction);
    }
    connect(news, &QLabel::linkActivated, this, [this]() {
        if (m_draft) {
            m_draft->uncheckNewChanges();
        }
    });
    connect(done, &QLabel::linkActivated, this, [this]() {
        if (m_draft) {
            startPush(m_draft->root(), m_mainWindow);
        }
    });

    amend->setObjectName(QStringLiteral("gitCommitAmend"));
    amend->setText(i18nc("@option:check", "&Amend last commit"));
    amend->setToolTip(i18nc("@info:tooltip",
                            "Replace the last commit by one with its changes, "
                            "the chosen files and this message"));
    connect(amend, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_draft) {
            m_draft->setAmend(checked);
        }
    });

    suggest->setObjectName(QStringLiteral("gitCommitSuggest"));
    suggest->setIcon(QIcon::fromTheme(QStringLiteral("dialog-messages")));
    suggest->setText(i18nc("@action:button", "Suggest Message"));
    suggest->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    suggest->setToolTip(i18nc("@info:tooltip",
                              "Asks the AI assistant for a message: the request "
                              "is put into its input field, and you send it."));
    suggest->setVisible(false);
    connect(suggest, &QToolButton::clicked, this, &CommitControls::askForMessage);
    recent->setObjectName(QStringLiteral("gitCommitRecent"));
    recent->setIcon(QIcon::fromTheme(QStringLiteral("view-history")));
    recent->setToolTip(i18nc("@info:tooltip", "Recent messages"));
    recent->setPopupMode(QToolButton::InstantPopup);
    recent->setText(i18nc("@action:button", "Recent Messages"));
    recent->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    recent->setMenu(new QMenu(recent));
    connect(recent->menu(), &QMenu::aboutToShow, this, &CommitControls::fillRecentMenu);

    commit->setObjectName(QStringLiteral("gitCommitButton"));
    commit->setText(i18nc("@action:button", "Commit"));
    commit->setIcon(QIcon::fromTheme(QStringLiteral("vcs-commit")));
    commit->setToolTip(i18nc("@info:tooltip", "Commit the checked files (Ctrl+Enter)"));
    commit->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    commit->setPopupMode(QToolButton::MenuButtonPopup);
    auto *menu = new QMenu(commit);
    connect(menu->addAction(commit->icon(), i18nc("@action:inmenu", "Commit")), &QAction::triggered, this, [this]() {
        start(false, false);
    });
    if (stayOffered) {
        connect(menu->addAction(i18nc("@action:inmenu the window stays open", "Commit and Stay")), &QAction::triggered, this, [this]() {
            start(true, false);
        });
    }
    QAction *push = menu->addAction(QIcon::fromTheme(QStringLiteral("vcs-push")), i18nc("@action:inmenu", "Commit and Push"));
    push->setObjectName(QStringLiteral("gitCommitAndPush"));
    connect(push, &QAction::triggered, this, [this]() {
        start(false, true);
    });
    commit->setMenu(menu);
    connect(commit, &QToolButton::clicked, this, [this]() {
        start(false, false);
    });
    update();
}

CommitControls::~CommitControls() = default;

QHBoxLayout *CommitControls::messageActions()
{
    auto *row = new QHBoxLayout;
    row->addWidget(suggest);
    row->addWidget(recent);
    row->addStretch();
    return row;
}

void CommitControls::setMainWindow(QWidget *window)
{
    m_mainWindow = window;
    const Orcinus::WindowContext *context = window ? GitWindowExtension::contextOf(window) : nullptr;
    suggest->setVisible(context && context->isAiAvailable());
}

void CommitControls::askForMessage()
{
    Orcinus::WindowContext *context = m_mainWindow ? GitWindowExtension::contextOf(m_mainWindow) : nullptr;
    if (!context || !m_draft) {
        return;
    }
    const QStringList paths = m_draft->checkedPaths();
    QString files;
    if (paths.isEmpty()) {
        files = i18nc("@info part of a request to an AI assistant", "all changes");
    } else if (paths.size() <= 20) {
        files = i18nc("@info part of a request to an AI assistant, %1 is a list of files", "these files: %1", paths.join(QStringLiteral(", ")));
    } else {
        files = i18ncp("@info part of a request to an AI assistant", "the %1 checked file", "the %1 checked files", paths.size());
    }
    context->askAi(i18nc("@info a request to an AI assistant; %1 is a folder, %2 what to commit, %3 a number",
                         "Suggest a commit message for %2 in the Git repository %1. Read the changes with the Git tools of Orcinus (status, diff). "
                         "Write a first line of at most %3 characters, an empty line, then what changed and why. Put the message into the "
                         "commit form with the Git tool set_commit_message, so the user can review it there; if that tool is not available, "
                         "write it in your answer. Do not commit.",
                         m_draft->root(),
                         files,
                         GitSettings::instance()->summaryLength()));
}

void CommitControls::askAboutFailure(const QString &error)
{
    Orcinus::WindowContext *context = m_mainWindow ? GitWindowExtension::contextOf(m_mainWindow) : nullptr;
    if (!context || !context->isAiAvailable() || !m_draft) {
        return;
    }
    // Into the input field only: the user decides whether to send it.
    context->askAi(i18nc("@info a request to an AI assistant; %1 is a folder, %2 the error message of Git",
                         "The commit in the Git repository %1 failed with this message:\n\n%2\n\nFind out why, and tell me how to fix it.",
                         m_draft->root(),
                         error.trimmed()));
}

void CommitControls::setDraft(CommitDraft *draft)
{
    if (m_draft) {
        m_draft->disconnect(this);
    }
    m_draft = draft;
    m_pushAfterwards = false;
    m_startedHere = false;
    if (draft) {
        connect(draft, &CommitDraft::messageChanged, this, &CommitControls::updateMessage);
        connect(draft, &CommitDraft::changed, this, &CommitControls::update);
        connect(draft, &CommitDraft::commitFailed, this, [this](const QString &error) {
            // Only the form the commit was started in: the panel and the window share the draft.
            if (std::exchange(m_startedHere, false)) {
                askAboutFailure(error);
            }
        });
        connect(draft, &CommitDraft::committed, this, [this]() {
            m_startedHere = false;
            if (std::exchange(m_pushAfterwards, false)) {
                startPush(m_draft->root(), m_mainWindow);
            }
        });
    }
    updateMessage();
    update();
}

bool CommitControls::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == message && (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride)) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->modifiers().testFlag(Qt::ControlModifier) && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)) {
            if (event->type() == QEvent::KeyPress) {
                start(false, false);
            }
            event->accept(); // not a shortcut of the main window
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
}

void CommitControls::start(bool stay, bool push)
{
    if (!m_draft || !m_draft->canCommit()) {
        return;
    }
    m_pushAfterwards = push;
    m_startedHere = true;
    Q_EMIT started(stay);
    m_draft->commit();
    if (!m_draft->isCommitting()) {
        m_pushAfterwards = false; // it was not possible, see problem()
        m_startedHere = false;
    }
}

void CommitControls::fillRecentMenu()
{
    QMenu *menu = recent->menu();
    menu->clear();
    const QStringList messages = m_draft ? m_draft->recentMessages() : QStringList();
    for (const QString &text : messages) {
        QString title = recent->fontMetrics().elidedText(text.section(QLatin1Char('\n'), 0, 0), Qt::ElideRight, 400);
        QAction *action = menu->addAction(title.replace(QLatin1Char('&'), QLatin1String("&&")));
        action->setToolTip(text.toHtmlEscaped());
        connect(action, &QAction::triggered, this, [this, text]() {
            if (m_draft) {
                m_draft->setMessage(text);
                message->setFocus();
            }
        });
    }
    if (messages.isEmpty()) {
        menu->addAction(i18nc("@item:inmenu", "No recent messages"))->setEnabled(false);
    }
}

void CommitControls::updateMessage()
{
    const QString text = m_draft ? m_draft->message() : QString();
    if (message->toPlainText() != text) {
        const QSignalBlocker blocker(message);
        message->setPlainText(text);
        message->moveCursor(QTextCursor::End);
    }
    const QStringList lines = text.split(QLatin1Char('\n'));
    const int summaryLength = int(lines.constFirst().size());
    const int best = GitSettings::instance()->summaryLength();
    length->setText(QStringLiteral("%1/%2").arg(summaryLength).arg(best));
    if (summaryLength > best) {
        hint->setText(i18nc("@info", "The first line is the summary: %1 characters, better at most %2.", summaryLength, best));
    } else if (lines.size() > 1 && !lines.at(1).trimmed().isEmpty()) {
        hint->setText(i18nc("@info", "Leave the second line empty: it separates the summary from the description."));
    } else {
        hint->clear();
    }
    hint->setVisible(!hint->text().isEmpty());
}

void CommitControls::update()
{
    const bool busy = m_draft && m_draft->isCommitting();
    message->setReadOnly(!m_draft || busy);
    recent->setEnabled(m_draft && !busy);
    suggest->setEnabled(m_draft && !busy);
    amend->setEnabled(m_draft && !busy && m_draft->canAmend());
    {
        const QSignalBlocker blocker(amend);
        amend->setChecked(m_draft && m_draft->amend());
    }
    commit->setEnabled(m_draft && m_draft->canCommit());
    commit->setText(busy ? i18nc("@action:button while it runs", "Committing…") : i18nc("@action:button", "Commit"));

    // A failed commit in red, so it is not missed; a reason to wait or a warning in yellow.
    const QString problemText = m_draft ? m_draft->problem() : QString();
    if (!problemText.isEmpty()) {
        const bool error = m_draft->problemIsError();
        problem->setMessageType(error ? KMessageWidget::Error : KMessageWidget::Warning);
        problem->setIcon(QIcon::fromTheme(error ? QStringLiteral("dialog-error") : QStringLiteral("dialog-warning")));
        problem->setText(problemText);
    }
    problem->setVisible(!problemText.isEmpty());

    const QString lfsProblem = m_draft ? m_draft->lfsProblem() : QString();
    const QString largeFileHint = m_draft && lfsProblem.isEmpty() ? m_draft->largeFileHint() : QString();
    // The most important one: the commit is not possible, it does lasting damage, it has to be pushed with care.
    const QString lfsText = !lfsProblem.isEmpty() ? lfsProblem : !largeFileHint.isEmpty() ? largeFileHint : m_draft ? m_draft->lfsHint() : QString();
    if (!lfsText.isEmpty()) {
        const auto offer = [this](QAction *action, bool offered) {
            if (offered != lfs->actions().contains(action)) {
                offered ? lfs->addAction(action) : lfs->removeAction(action);
            }
        };
        offer(m_setUpLfs, !lfsProblem.isEmpty() && m_draft->canSetUpLfs());
        offer(m_storeInLfs, !largeFileHint.isEmpty() && m_draft->canStoreInLfs());
        if (!largeFileHint.isEmpty()) {
            const QString path = m_draft->largeFile();
            QString type = GitRepository::typePattern(path).isEmpty() ? QString() : QLatin1String("*.") + QFileInfo(path).suffix();
            m_storeInLfs->setText(
                type.isEmpty()
                    ? i18nc("@action:button", "Store in Git LFS")
                    : i18nc("@action:button %1 is a pattern like *.psd", "Store All %1 in Git LFS", type.replace(QLatin1Char('&'), QLatin1String("&&"))));
        }
        lfs->setText(lfsText);
    }
    lfs->setVisible(!lfsText.isEmpty());

    const QStringList changes = m_draft ? m_draft->newChanges() : QStringList();
    news->setVisible(!changes.isEmpty());
    news->setToolTip(changes.mid(0, 20).join(QLatin1Char('\n')).toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br/>")));
    news->setText(i18ncp("@info changed files that were checked by themselves",
                         "%1 new change is checked as well.",
                         "%1 new changes are checked as well.",
                         int(changes.size()))
                  + QStringLiteral(" <a href=\"uncheck\">%1</a>").arg(i18nc("@action link: leave the new changes out of the commit", "Uncheck")));

    const QString summary = m_draft ? m_draft->summary() : QString();
    done->setVisible(!summary.isEmpty());
    done->setText(summary.toHtmlEscaped() + QStringLiteral(" <a href=\"push\">%1</a>").arg(i18nc("@action link", "Push")));
}

#include "moc_commitwidgets.cpp"
