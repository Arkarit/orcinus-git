/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "revertdialog.h"

#include "commitwidgets.h"
#include "gitfilelist.h"
#include "gitoperations.h"
#include "gitrepository.h"
#include "state.h"

#include <KIO/CopyJob>
#include <KJobWidgets>
#include <KLocalizedString>

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>

RevertDialog::RevertDialog(const QString &root, QWidget *mainWindow, const QStringList &paths)
    : QDialog(nullptr)
    , m_root(root)
    , m_mainWindow(mainWindow)
{
    setObjectName(QStringLiteral("gitRevertWindow"));
    setWindowTitle(i18nc("@title:window %1 is the folder name of a repository", "%1 – Revert", QDir(root).dirName()));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("edit-undo")));
    setWindowFlags(Qt::Window);

    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel(i18nc("@info", "The changes of the checked files are undone. The files go to the trash first, so nothing is lost."));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    const std::pair<const char *, QString> kinds[] = {{"all", i18nc("@action link: check these files", "All")},
                                                      {"none", i18nc("@action link: check these files", "None")},
                                                      {"added", i18nc("@action link: check these files", "Added")},
                                                      {"deleted", i18nc("@action link: check these files", "Deleted")},
                                                      {"modified", i18nc("@action link: check these files", "Modified")}};
    QString links;
    for (const auto &[kind, text] : kinds) {
        links += QStringLiteral(" &nbsp;<a href=\"%1\">%2</a>").arg(QLatin1String(kind), text.toHtmlEscaped());
    }
    auto *checkLinks = new QLabel(i18nc("@label followed by links: All, None…", "Check:").toHtmlEscaped() + links);
    checkLinks->setObjectName(QStringLiteral("gitRevertCheck"));
    checkLinks->setTextInteractionFlags(Qt::TextBrowserInteraction);
    checkLinks->setWordWrap(true);
    connect(checkLinks, &QLabel::linkActivated, this, &RevertDialog::check);
    layout->addWidget(checkLinks);

    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    m_files = new GitFileList(GitFileList::Form::Full, QStringLiteral("gitRevertFiles"));
    m_files->setColumnShownByDefault(GitFileModel::ExtensionColumn, false); // the list is narrow
    m_files->setCheckable(true);
    m_files->files()->setPartialCheckOffered(false); // always the whole file
    splitter->addWidget(m_files);
    m_diff = new CommitDiffView;
    m_diff->setObjectName(QStringLiteral("gitRevertDiff"));
    splitter->addWidget(m_diff);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    layout->addWidget(splitter, 1);

    auto *optionsRow = new QHBoxLayout;
    m_deleteAdded = new QCheckBox(i18nc("@option:check", "&Delete added files (otherwise they stay as untracked files)"));
    m_deleteAdded->setObjectName(QStringLiteral("gitRevertDeleteAdded"));
    optionsRow->addWidget(m_deleteAdded);
    optionsRow->addStretch();
    m_count = new QLabel;
    m_count->setObjectName(QStringLiteral("gitRevertCount"));
    optionsRow->addWidget(m_count);
    layout->addLayout(optionsRow);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    m_revert = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-undo")), i18nc("@action:button", "&Revert"));
    m_revert->setObjectName(QStringLiteral("gitRevertButton"));
    m_revert->setDefault(true);
    buttons->addWidget(m_revert);
    auto *cancel = new QPushButton(QIcon::fromTheme(QStringLiteral("dialog-cancel")), i18nc("@action:button", "Cancel"));
    cancel->setAutoDefault(false);
    buttons->addWidget(cancel);
    layout->addLayout(buttons);

    connect(m_revert, &QPushButton::clicked, this, &RevertDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QWidget::close);
    connect(m_files, &GitFileList::currentPathChanged, this, [this]() {
        m_diff->setPath(m_files->currentPath());
    });
    connect(m_files->files(), &GitFileModel::checkStateChanged, this, &RevertDialog::updateLabels);
    if (mainWindow) {
        // Without a parent it can lie behind the main window, but it does not outlive it.
        connect(mainWindow, &QObject::destroyed, this, &QWidget::close);
    }

    read(paths);
    const KConfigGroup state = stateGroup(QStringLiteral("Revert Window"));
    resize(state.readEntry("Size", QSize(1050, 620)));
}

RevertDialog::~RevertDialog()
{
    stateGroup(QStringLiteral("Revert Window")).writeEntry("Size", size());
}

RevertDialog *RevertDialog::open(const QString &root, QWidget *mainWindow, const QStringList &paths)
{
    const QWidgetList widgets = QApplication::topLevelWidgets();
    for (QWidget *widget : widgets) {
        auto *window = qobject_cast<RevertDialog *>(widget);
        if (window && window->m_root == root && window->isVisible()) {
            if (!window->m_running) {
                window->read(paths);
            }
            window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
            window->raise();
            window->activateWindow();
            return window;
        }
    }
    auto *window = new RevertDialog(root, mainWindow, paths);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
    return window;
}

QList<GitStatus::Entry> RevertDialog::revertable(const QList<GitStatus::Entry> &entries, const QStringList &paths)
{
    QList<GitStatus::Entry> result;
    for (const GitStatus::Entry &entry : entries) {
        if (entry.untracked || entry.version == KVersionControlPlugin::IgnoredVersion || entry.version == KVersionControlPlugin::ConflictingVersion) {
            continue;
        }
        const bool chosen = paths.isEmpty() || std::any_of(paths.cbegin(), paths.cend(), [&entry](const QString &path) {
                                return GitStatus::isBelow(entry.path, path) || (!entry.originalPath.isEmpty() && GitStatus::isBelow(entry.originalPath, path));
                            });
        if (chosen) {
            result.append(entry);
        }
    }
    return result;
}

GitFileList *RevertDialog::files() const
{
    return m_files;
}

QString RevertDialog::diffText() const
{
    return m_diff->toPlainText();
}

void RevertDialog::setDeleteAdded(bool deleteAdded)
{
    m_deleteAdded->setChecked(deleteAdded);
}

void RevertDialog::read(const QStringList &paths)
{
    // At once, so the window does not open empty; git status is quick.
    m_paths = paths;
    m_entries = revertable(GitRepository(m_root).changes().sortedEntries(), paths);
    m_files->setFiles(m_root, m_entries);
    m_diff->setEntries(m_root, m_entries);
    check(QStringLiteral("all"));
    const QModelIndex group = m_files->model()->index(0, 0);
    m_files->setCurrentIndex(m_files->model()->index(0, 0, group));
    updateLabels();
}

void RevertDialog::check(const QString &kind)
{
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        const bool added = entry.version == KVersionControlPlugin::AddedVersion;
        const bool deleted = entry.version == KVersionControlPlugin::RemovedVersion;
        const bool checked = kind == QLatin1String("all") || (kind == QLatin1String("added") && added) || (kind == QLatin1String("deleted") && deleted)
            || (kind == QLatin1String("modified") && !added && !deleted);
        m_files->files()->setCheckState(entry.path, checked ? Qt::Checked : Qt::Unchecked);
    }
    updateLabels();
}

void RevertDialog::updateLabels()
{
    const int checked = int(std::count_if(m_entries.cbegin(), m_entries.cend(), [this](const GitStatus::Entry &entry) {
        return m_files->files()->checkState(entry.path) != Qt::Unchecked;
    }));
    m_count->setText(m_entries.isEmpty() ? i18nc("@info:status", "Nothing to revert")
                                         : i18nc("@info:status", "%1 of %2 files checked", checked, int(m_entries.size())));
    m_revert->setEnabled(checked > 0 && !m_running);
}

void RevertDialog::accept()
{
    if (m_running) {
        return;
    }
    QList<GitStatus::Entry> checked;
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        if (m_files->files()->checkState(entry.path) != Qt::Unchecked) {
            checked.append(entry);
        }
    }
    if (checked.isEmpty()) {
        return;
    }
    if (GitOperations::instance()->isRunning(m_root)) {
        fail(i18nc("@info", "Another git operation is running in this repository. Try again when it has finished."));
        return;
    }
    revert(checked, m_deleteAdded->isChecked());
}

void RevertDialog::revert(const QList<GitStatus::Entry> &entries, bool deleteAdded)
{
    m_running = true;
    updateLabels();
    const GitRepository::RevertPlan plan = GitRepository(m_root).revertPlan(entries, deleteAdded);
    const auto runGit = [this, plan, count = int(entries.size())]() {
        auto *watcher = new QFutureWatcher<QString>(this);
        connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, count]() {
            watcher->deleteLater();
            const QString error = watcher->result();
            GitOperations::instance()->notifyChanged(
                m_root,
                error.isEmpty()
                    ? i18ncp("@info:status", "Reverted %1 file. Its old state is in the trash.", "Reverted %1 files. Their old state is in the trash.", count)
                    : QString());
            if (!error.isEmpty()) {
                fail(error);
                return;
            }
            m_running = false;
            Q_EMIT finished(QString());
            QDialog::accept();
        });
        watcher->setFuture(QtConcurrent::run([root = m_root, plan]() {
            return GitRepository(root).revert(plan);
        }));
    };
    if (plan.toTrash.isEmpty()) {
        runGit();
        return;
    }
    QList<QUrl> urls;
    for (const QString &path : plan.toTrash) {
        urls.append(QUrl::fromLocalFile(m_root + QLatin1Char('/') + path));
    }
    KIO::Job *job = KIO::trash(urls, KIO::HideProgressInfo);
    KJobWidgets::setWindow(job, this);
    connect(job, &KJob::result, this, [this, runGit](KJob *job) {
        if (job->error()) {
            // Some files may be in the trash already; git has not touched any.
            fail(i18nc("@info %1 is an error message", "The files could not be moved to the trash, so nothing was reverted.\n\n%1", job->errorString()));
            GitOperations::instance()->notifyChanged(m_root, QString());
            return;
        }
        runGit();
    });
}

void RevertDialog::fail(const QString &error)
{
    m_running = false;
    read(m_paths); // what is left to revert
    Q_EMIT finished(error);
    QMessageBox box(QMessageBox::Warning, i18nc("@title:window", "Revert"), error, QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);
    box.exec();
}

#include "moc_revertdialog.cpp"
