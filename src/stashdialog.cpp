/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "stashdialog.h"

#include "commitwidgets.h"
#include "gitfilelist.h"
#include "gitoperations.h"
#include "gitrepository.h"
#include "state.h"

#include <KLocalizedString>

#include <QApplication>
#include <QDir>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>

StashDialog::StashDialog(const QString &root, QWidget *mainWindow, const QStringList &paths)
    : QDialog(nullptr)
    , m_root(root)
{
    setObjectName(QStringLiteral("gitStashWindow"));
    setWindowTitle(i18nc("@title:window %1 is the folder name of a repository", "%1 – Stash Changes", QDir(root).dirName()));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("vcs-stash")));
    setWindowFlags(Qt::Window);

    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel(i18nc("@info",
                                   "The changes of the checked files are put aside, and the files are as in the last commit again. "
                                   "The menu Stash can bring the changes back."));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto *form = new QFormLayout;
    m_name = new QLineEdit;
    m_name->setObjectName(QStringLiteral("gitStashName"));
    const QString branch = GitRepository(root).currentBranch();
    m_name->setPlaceholderText(branch.isEmpty() ? i18nc("@info:placeholder", "Changes without a branch")
                                                : i18nc("@info:placeholder %1 is a branch", "Changes on %1", branch));
    form->addRow(i18nc("@label:textbox", "&Name:"), m_name);
    layout->addLayout(form);

    const std::pair<const char *, QString> kinds[] = {{"all", i18nc("@action link: check these files", "All")},
                                                      {"none", i18nc("@action link: check these files", "None")},
                                                      {"versioned", i18nc("@action link: check these files", "Versioned")},
                                                      {"new", i18nc("@action link: check these files", "Untracked")}};
    QString links;
    for (const auto &[kind, text] : kinds) {
        links += QStringLiteral(" &nbsp;<a href=\"%1\">%2</a>").arg(QLatin1String(kind), text.toHtmlEscaped());
    }
    auto *checkLinks = new QLabel(i18nc("@label followed by links: All, None…", "Check:").toHtmlEscaped() + links);
    checkLinks->setObjectName(QStringLiteral("gitStashCheck"));
    checkLinks->setTextInteractionFlags(Qt::TextBrowserInteraction);
    checkLinks->setWordWrap(true);
    connect(checkLinks, &QLabel::linkActivated, this, &StashDialog::check);
    layout->addWidget(checkLinks);

    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    m_files = new GitFileList(GitFileList::Form::Full, QStringLiteral("gitStashFiles"));
    m_files->setColumnShownByDefault(GitFileModel::ExtensionColumn, false); // the list is narrow
    m_files->setCheckable(true);
    m_files->files()->setPartialCheckOffered(false); // always the whole file
    splitter->addWidget(m_files);
    m_diff = new CommitDiffView;
    m_diff->setObjectName(QStringLiteral("gitStashDiff"));
    splitter->addWidget(m_diff);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    layout->addWidget(splitter, 1);

    auto *bottom = new QHBoxLayout;
    m_count = new QLabel;
    m_count->setObjectName(QStringLiteral("gitStashCount"));
    bottom->addWidget(m_count, 1);
    m_stash = new QPushButton(QIcon::fromTheme(QStringLiteral("vcs-stash")), i18nc("@action:button", "&Stash"));
    m_stash->setObjectName(QStringLiteral("gitStashButton"));
    m_stash->setDefault(true);
    bottom->addWidget(m_stash);
    auto *cancel = new QPushButton(QIcon::fromTheme(QStringLiteral("dialog-cancel")), i18nc("@action:button", "Cancel"));
    cancel->setAutoDefault(false);
    bottom->addWidget(cancel);
    layout->addLayout(bottom);

    connect(m_stash, &QPushButton::clicked, this, &StashDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QWidget::close);
    connect(m_files, &GitFileList::currentPathChanged, this, [this]() {
        m_diff->setPath(m_files->currentPath());
    });
    connect(m_files->files(), &GitFileModel::checkStateChanged, this, &StashDialog::updateLabels);
    if (mainWindow) {
        // Without a parent it can lie behind the main window, but it does not outlive it.
        connect(mainWindow, &QObject::destroyed, this, &QWidget::close);
    }

    read();
    checkPaths(paths);
    resize(stateGroup(QStringLiteral("Stash Window")).readEntry("Size", QSize(1050, 620)));
}

StashDialog::~StashDialog()
{
    stateGroup(QStringLiteral("Stash Window")).writeEntry("Size", size());
}

StashDialog *StashDialog::open(const QString &root, QWidget *mainWindow, const QStringList &paths)
{
    const QWidgetList widgets = QApplication::topLevelWidgets();
    for (QWidget *widget : widgets) {
        auto *window = qobject_cast<StashDialog *>(widget);
        if (window && window->m_root == root && window->isVisible()) {
            if (!window->m_running) {
                window->read();
                window->checkPaths(paths);
            }
            window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
            window->raise();
            window->activateWindow();
            return window;
        }
    }
    auto *window = new StashDialog(root, mainWindow, paths);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
    return window;
}

GitFileList *StashDialog::files() const
{
    return m_files;
}

QList<GitStatus::Entry> StashDialog::checkedEntries() const
{
    QList<GitStatus::Entry> checked;
    for (const GitStatus::Entry &entry : m_entries) {
        if (m_files->files()->checkState(entry.path) != Qt::Unchecked) {
            checked.append(entry);
        }
    }
    return checked;
}

QStringList StashDialog::checkedPaths() const
{
    QStringList paths;
    const QList<GitStatus::Entry> checked = checkedEntries();
    for (const GitStatus::Entry &entry : checked) {
        paths.append(entry.path);
    }
    return paths;
}

void StashDialog::setName(const QString &name)
{
    m_name->setText(name);
}

void StashDialog::read()
{
    // At once, so the window does not open empty; git status is quick.
    m_entries = GitRepository(m_root).changes(GitRepository::NewFolders::WithFiles).sortedEntries();
    m_entries.removeIf([](const GitStatus::Entry &entry) {
        // Git does not stash conflicts, nor repositories inside this one.
        return entry.version == KVersionControlPlugin::ConflictingVersion || entry.path.endsWith(QLatin1Char('/'));
    });
    m_files->setFiles(m_root, m_entries);
    m_diff->setEntries(m_root, m_entries);
}

void StashDialog::checkPaths(const QStringList &paths)
{
    if (paths.isEmpty()) {
        check(QStringLiteral("versioned"));
        if (!m_entries.isEmpty()) {
            const QModelIndex group = m_files->model()->index(0, 0);
            m_files->setCurrentIndex(m_files->model()->index(0, 0, group));
        }
        return;
    }
    check(QStringLiteral("none"));
    QString first;
    for (const QString &path : paths) {
        QList<GitStatus::Entry> below;
        std::copy_if(m_entries.cbegin(), m_entries.cend(), std::back_inserter(below), [&path](const GitStatus::Entry &entry) {
            return GitStatus::isBelow(entry.path, path) || (!entry.originalPath.isEmpty() && GitStatus::isBelow(entry.originalPath, path));
        });
        // The untracked files of a folder only if there is nothing else in it.
        const bool versioned = std::any_of(below.cbegin(), below.cend(), [](const GitStatus::Entry &entry) {
            return !entry.untracked;
        });
        for (const GitStatus::Entry &entry : std::as_const(below)) {
            if (!versioned || !entry.untracked) {
                m_files->files()->setCheckState(entry.path, Qt::Checked);
                first = first.isEmpty() ? entry.path : first;
            }
        }
    }
    if (!first.isEmpty()) {
        m_files->setCurrentPath(first);
    }
    updateLabels();
}

void StashDialog::check(const QString &kind)
{
    for (const GitStatus::Entry &entry : std::as_const(m_entries)) {
        const bool checked =
            kind == QLatin1String("all") || (kind == QLatin1String("versioned") && !entry.untracked) || (kind == QLatin1String("new") && entry.untracked);
        m_files->files()->setCheckState(entry.path, checked ? Qt::Checked : Qt::Unchecked);
    }
    updateLabels();
}

void StashDialog::updateLabels()
{
    const int checked = int(checkedEntries().size());
    m_count->setText(m_entries.isEmpty() ? i18nc("@info:status", "Nothing to stash")
                                         : i18nc("@info:status", "%1 of %2 files checked", checked, int(m_entries.size())));
    m_stash->setEnabled(checked > 0 && !m_running);
}

void StashDialog::accept()
{
    const QList<GitStatus::Entry> checked = checkedEntries();
    if (m_running || checked.isEmpty()) {
        return;
    }
    if (GitOperations::instance()->isRunning(m_root)) {
        fail(i18nc("@info", "Another git operation is running in this repository. Try again when it has finished."));
        return;
    }
    m_running = true;
    updateLabels();
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, count = int(checked.size())]() {
        watcher->deleteLater();
        const QString error = watcher->result();
        m_running = false;
        GitOperations::instance()->notifyChanged(
            m_root,
            error.isEmpty() ? i18ncp("@info:status", "Stashed the changes of %1 file.", "Stashed the changes of %1 files.", count) : QString());
        if (!error.isEmpty()) {
            fail(error);
            return;
        }
        Q_EMIT finished(QString());
        QDialog::accept();
    });
    watcher->setFuture(QtConcurrent::run([root = m_root, checked, name = m_name->text().trimmed()]() {
        return GitRepository(root).stash(checked, name);
    }));
}

void StashDialog::fail(const QString &error)
{
    const QStringList checked = checkedPaths();
    read(); // what is left to stash
    check(QStringLiteral("none"));
    for (const QString &path : checked) {
        m_files->files()->setCheckState(path, Qt::Checked);
    }
    updateLabels();
    Q_EMIT finished(error);
    QMessageBox box(QMessageBox::Warning, i18nc("@title:window", "Stash Changes"), error, QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);
    box.exec();
}

#include "moc_stashdialog.cpp"
