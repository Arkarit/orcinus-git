/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "giterrordialog.h"

#include "gitoperations.h"
#include "gitrepository.h"
#include "gitwindowextension.h"

#include <Orcinus/WindowContext>

#include <KLocalizedString>

#include <QDialogButtonBox>
#include <QDir>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

namespace
{
/// The files that git lists after @p intro, e.g. after "would be overwritten by merge:". Git indents
/// them with a tab, but the output may come without it.
QStringList filesAfter(const QString &output, const QString &intro)
{
    QStringList lines = output.mid(output.indexOf(intro)).split(QLatin1Char('\n'));
    lines.removeFirst();
    QStringList found;
    for (const QString &line : std::as_const(lines)) {
        const QString file = line.trimmed();
        if (file.isEmpty() || file.startsWith(QLatin1String("Please ")) || file.startsWith(QLatin1String("Aborting")) || file.contains(QLatin1String(": "))) {
            break;
        }
        found.append(file);
    }
    return found;
}

/// @return The branch (or the short commit) that "git switch" with these arguments leads to.
QString switchTarget(const QStringList &arguments)
{
    const qsizetype create = arguments.indexOf(QLatin1String("--create"));
    if (create >= 0) {
        return arguments.value(create + 1); // the start may follow
    }
    const QString last = arguments.value(arguments.size() - 1);
    if (arguments.contains(QLatin1String("--track"))) {
        return last.section(QLatin1Char('/'), 1); // "origin/x" becomes the local branch "x"
    }
    return arguments.contains(QLatin1String("--detach")) ? last.left(10) : last;
}

bool containsAny(const QString &output, std::initializer_list<const char *> texts)
{
    return std::any_of(texts.begin(), texts.end(), [&output](const char *text) {
        return output.contains(QLatin1String(text));
    });
}
}

GitErrorDialog::Explanation GitErrorDialog::explain(GitJob::Operation operation, const QString &output)
{
    // Git's messages are not translated (LC_ALL=C.UTF-8).
    if (operation == GitJob::Operation::Push && output.contains(QLatin1String("[rejected]")) && containsAny(output, {"(fetch first)", "(non-fast-forward)"})) {
        return {i18nc("@info", "The remote repository has commits that are not here yet. Pull them first, then push again."), true};
    }
    const QString overwritten = QStringLiteral("Your local changes to the following files would be overwritten");
    const bool switching = operation == GitJob::Operation::SwitchBranch;
    if (output.contains(overwritten)) {
        const QString files = filesAfter(output, overwritten).join(QLatin1String(", "));
        if (switching) {
            return {i18nc("@info %1 is a list of files",
                          "Your changes to these files are not committed yet and would be overwritten: %1. Commit them first, or stash "
                          "them and switch.",
                          files),
                    false,
                    true};
        }
        return {i18nc("@info %1 is a list of files",
                      "Your changes to these files are not committed yet and would be overwritten: %1. Commit them first, then try again.",
                      files)};
    }
    const QString untracked = QStringLiteral("untracked working tree files would be");
    if (output.contains(untracked)) {
        const QString files = filesAfter(output, untracked).join(QLatin1String(", "));
        if (switching) {
            return {
                i18nc("@info %1 is a list of files", "These untracked files are in the way: %1. Move, rename or delete them, or stash them and switch.", files),
                false,
                true,
                true};
        }
        return {i18nc("@info %1 is a list of files", "These untracked files are in the way: %1. Move, rename or delete them, then try again.", files)};
    }
    const bool stash = operation == GitJob::Operation::ApplyStash || operation == GitJob::Operation::PopStash;
    if (stash && output.contains(QLatin1String("CONFLICT ("))) {
        return {i18nc("@info",
                      "The changes conflict with the files as they are now. The files with conflicts are marked: resolve them in an editor. "
                      "The stash is kept: once you are done, you can delete it in Stash → Stash List….")};
    }
    if (stash && output.contains(QLatin1String("already exists, no checkout"))) {
        return {i18nc("@info", "Files of this stash exist already. Move, rename or delete them, then try again.")};
    }
    if (operation == GitJob::Operation::RevertCommit && containsAny(output, {"CONFLICT (", "could not revert"})) {
        return {i18nc("@info",
                      "Later commits changed the same parts of some files. These files are marked as conflicts: resolve them, check them "
                      "in the commit window and commit. Abort in the Git panel undoes it.")};
    }
    if (operation == GitJob::Operation::Merge && containsAny(output, {"CONFLICT (", "Automatic merge failed"})) {
        return {i18nc("@info",
                      "Both branches changed the same parts of some files. These files are marked as conflicts: resolve them, check them in "
                      "the commit window and commit, that concludes the merge. Abort Merge in the Git panel undoes it.")};
    }
    if (containsAny(output, {"CONFLICT (", "Automatic merge failed"})) {
        return {i18nc("@info",
                      "Some remote changes conflict with yours. The files with conflicts are marked: resolve them in an editor, check them "
                      "in the commit window and commit, that concludes the merge.")};
    }
    // The user closed the password dialog: not a wrong password.
    if (output.contains(QLatin1String("unable to read askpass response"))) {
        return {i18nc("@info", "Signing in to the remote repository was canceled.")};
    }
    if (containsAny(output, {"Authentication failed", "could not read Username", "could not read Password", "Permission denied (publickey"})) {
        return {i18nc("@info", "Git could not sign in to the remote repository. Check your user name and password, access token or SSH key.")};
    }
    if (containsAny(output, {"Could not resolve host", "Connection refused", "Connection timed out", "Failed to connect", "Network is unreachable"})) {
        return {i18nc("@info", "The remote repository cannot be reached. Check the network connection and the address of the remote repository.")};
    }
    if (containsAny(output, {"does not appear to be a git repository", "Repository not found"})) {
        return {i18nc("@info", "There is no repository at the address of the remote. Check the address, and whether you have access to it.")};
    }
    if (output.contains(QLatin1String("There is no tracking information for the current branch"))) {
        return {i18nc("@info", "The current branch has no branch in the remote repository to pull from. Push it once to publish it.")};
    }
    if (containsAny(output, {"No configured push destination", "No such remote"})) {
        return {i18nc("@info", "This repository has no remote repository to push to.")};
    }
    return {};
}

GitErrorDialog::GitErrorDialog(GitJob::Operation operation, const QString &root, const QString &output, QWidget *window, const QStringList &arguments)
    : QDialog(window ? window->window() : nullptr)
    , m_operation(operation)
    , m_root(root)
    , m_output(output.trimmed())
    , m_arguments(arguments)
{
    setObjectName(QStringLiteral("gitErrorBox"));
    setWindowTitle(i18nc("@title:window", "Git"));
    const Explanation explanation = explain(operation, m_output);

    auto *layout = new QVBoxLayout(this);
    auto *top = new QHBoxLayout;
    auto *icon = new QLabel;
    const int iconSize = style()->pixelMetric(QStyle::PM_MessageBoxIconSize, nullptr, this);
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("dialog-error")).pixmap(iconSize));
    icon->setAlignment(Qt::AlignTop);
    top->addWidget(icon);
    auto *texts = new QVBoxLayout;
    auto *title = new QLabel(headline());
    title->setObjectName(QStringLiteral("gitErrorHeadline"));
    title->setTextFormat(Qt::PlainText);
    QFont bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    texts->addWidget(title);
    auto *text = new QLabel(explanation.text);
    text->setObjectName(QStringLiteral("gitErrorExplanation"));
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    text->setVisible(!explanation.text.isEmpty());
    texts->addWidget(text);
    top->addLayout(texts, 1);
    layout->addLayout(top);

    // Git's own lines, as git breaks them: in a fixed font, so its hints stay readable. A line that is too
    // long, e.g. with an address, is broken at the edge, so that nobody has to scroll for the end of it.
    auto *details = new QPlainTextEdit(m_output);
    details->setObjectName(QStringLiteral("gitErrorOutput"));
    details->setReadOnly(true);
    details->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    details->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    const QFont fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    details->setFont(fixed);
    const QFontMetrics metrics(fixed);
    const int lines = std::clamp(int(m_output.count(QLatin1Char('\n'))) + 1, 3, 14);
    details->setMinimumHeight(metrics.lineSpacing() * lines + 2 * details->frameWidth() + 8);
    layout->addWidget(details, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    const QPointer<QWidget> parentWindow = window;
    if (explanation.offerPull) {
        auto *pull = buttons->addButton(i18nc("@action:button", "Pull"), QDialogButtonBox::ActionRole);
        pull->setObjectName(QStringLiteral("gitErrorPull"));
        pull->setIcon(QIcon::fromTheme(QStringLiteral("vcs-pull")));
        connect(pull, &QPushButton::clicked, this, [this, parentWindow]() {
            GitOperations::instance()->start(GitJob::Operation::Pull, m_root, {}, parentWindow);
            accept();
        });
    }
    if (explanation.offerStash) {
        auto *stash = buttons->addButton(i18nc("@action:button git stash, then switch the branch", "Stash and Switch"), QDialogButtonBox::ActionRole);
        stash->setObjectName(QStringLiteral("gitErrorStash"));
        stash->setIcon(QIcon::fromTheme(QStringLiteral("vcs-stash")));
        connect(stash, &QPushButton::clicked, this, [this, parentWindow, untracked = explanation.untrackedInTheWay]() {
            const QString branch = GitRepository(m_root).currentBranch();
            QStringList arguments;
            if (untracked) {
                arguments.append(QStringLiteral("--include-untracked"));
            }
            const QString target = switchTarget(m_arguments);
            arguments += {QStringLiteral("--message"),
                          branch.isEmpty() ? i18nc("@item name of a stash, %1 is a branch", "Before switching to %1", target)
                                           : i18nc("@item name of a stash, %1 and %2 are branches", "Before switching from %1 to %2", branch, target)};
            GitJob *job = GitOperations::instance()->start(GitJob::Operation::Stash, m_root, arguments, parentWindow);
            if (job) {
                connect(job, &KJob::result, GitOperations::instance(), [root = m_root, switchArguments = m_arguments, parentWindow](KJob *job) {
                    if (!job->error()) {
                        GitOperations::instance()->start(GitJob::Operation::SwitchBranch, root, switchArguments, parentWindow);
                    }
                });
            }
            accept();
        });
    }
    Orcinus::WindowContext *context = GitWindowExtension::contextOf(window ? window->window() : nullptr);
    if (context && context->isAiAvailable()) {
        auto *ask = buttons->addButton(i18nc("@action:button", "Ask the AI Assistant"), QDialogButtonBox::ActionRole);
        ask->setObjectName(QStringLiteral("gitErrorAskAi"));
        ask->setIcon(QIcon::fromTheme(QStringLiteral("help-hint")));
        const QPointer<Orcinus::WindowContext> safeContext = context;
        connect(ask, &QPushButton::clicked, this, [this, safeContext]() {
            if (safeContext) {
                // Into the input field only: the user decides whether to send it.
                safeContext->askAi(i18nc("@info a request to an AI assistant; %1 says what failed, %2 is a folder, %3 the error message of Git",
                                         "%1 (Git repository %2)\n\nGit's message:\n\n%3\n\nFind out why, and tell me how to fix it.",
                                         headline(),
                                         m_root,
                                         m_output));
            }
            accept();
        });
    }
    buttons->button(QDialogButtonBox::Close)->setDefault(true);
    layout->addWidget(buttons);

    const int width = std::min(metrics.horizontalAdvance(QLatin1Char('x')) * 90, 900);
    // As high as git's lines need; QPlainTextEdit would ask for more.
    resize(std::max(width, sizeHint().width()), minimumSizeHint().height());
}

GitErrorDialog::~GitErrorDialog() = default;

GitErrorDialog *GitErrorDialog::show(GitJob::Operation operation, const QString &root, const QString &output, QWidget *window, const QStringList &arguments)
{
    auto *dialog = new GitErrorDialog(operation, root, output, window, arguments);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    // Not exec(): the job ends whenever it wants, also while another dialog is open.
    dialog->open();
    return dialog;
}

QString GitErrorDialog::headline() const
{
    const QString name = QDir(m_root).dirName();
    switch (m_operation) {
    case GitJob::Operation::Fetch:
        return i18nc("@info %1 is the folder name of a repository", "Fetching the remote changes of %1 failed.", name);
    case GitJob::Operation::Pull:
        return i18nc("@info %1 is the folder name of a repository", "Pulling the remote changes into %1 failed.", name);
    case GitJob::Operation::Push:
        return i18nc("@info %1 is the folder name of a repository", "Pushing %1 failed.", name);
    case GitJob::Operation::SwitchBranch:
        return i18nc("@info %1 is the folder name of a repository", "Switching the branch of %1 failed.", name);
    case GitJob::Operation::DownloadLfs:
        return i18nc("@info %1 is the folder name of a repository", "Downloading the Git LFS files of %1 failed.", name);
    case GitJob::Operation::Stash:
        return i18nc("@info %1 is the folder name of a repository", "Stashing the changes of %1 failed.", name);
    case GitJob::Operation::ApplyStash:
    case GitJob::Operation::PopStash:
        return i18nc("@info %1 is the folder name of a repository", "Applying the stash in %1 failed.", name);
    case GitJob::Operation::Merge:
        return i18nc("@info %1 is the folder name of a repository", "Merging in %1 did not finish.", name);
    case GitJob::Operation::RevertCommit:
        return i18nc("@info %1 is the folder name of a repository", "Reverting the commit in %1 did not finish.", name);
    }
    return QString();
}

#include "moc_giterrordialog.cpp"
