/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "lfsactions.h"

#include "gitoperations.h"
#include "gitrepository.h"
#include "lfslocks.h"
#include "lfslockswindow.h"

#include <KLocalizedString>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>

#include <algorithm>

namespace
{
/// As git decides it: a zero byte near the beginning.
bool isBinary(const QString &fileName)
{
    QFile file(fileName);
    return QFileInfo(file).isFile() && file.open(QIODevice::ReadOnly) && file.read(8000).contains('\0');
}
}

LfsActions::LfsActions(QObject *parent)
    : QObject(parent)
    , m_storeType(new QAction(QIcon::fromTheme(QStringLiteral("folder-cloud")), QString(), this))
{
    m_storeType->setObjectName(QStringLiteral("gitLfsStoreType"));
    connect(m_storeType, &QAction::triggered, this, &LfsActions::storeType);

    m_menu = std::make_unique<QMenu>(i18nc("@title:menu in the menu Git: Git Large File Storage", "LFS"));
    m_menu->menuAction()->setObjectName(QStringLiteral("gitLfs"));
    m_lock = m_menu->addAction(QIcon::fromTheme(QStringLiteral("object-locked")), i18nc("@action:inmenu Git LFS: nobody else can change the file", "Lock"));
    m_lock->setObjectName(QStringLiteral("gitLfsLock"));
    connect(m_lock, &QAction::triggered, this, [this]() {
        const LfsLocks *locks = LfsLocks::of(m_root);
        QStringList files;
        for (const QString &path : std::as_const(m_files)) {
            if (locks->lockOf(path).id.isEmpty()) {
                files.append(path);
            }
        }
        LfsLocks::of(m_root)->lock(files, QApplication::activeWindow());
    });
    m_unlock = m_menu->addAction(QIcon::fromTheme(QStringLiteral("object-unlocked")), i18nc("@action:inmenu Git LFS", "Unlock"));
    m_unlock->setObjectName(QStringLiteral("gitLfsUnlock"));
    connect(m_unlock, &QAction::triggered, this, [this]() {
        const LfsLocks *locks = LfsLocks::of(m_root);
        QList<GitRepository::LfsLock> chosen;
        for (const QString &path : std::as_const(m_files)) {
            GitRepository::LfsLock lock = locks->lockOf(path);
            if (lock.id.isEmpty() && !locks->isKnown()) {
                lock.path = path; // the server has not answered yet, but it knows
                lock.ours = true;
            }
            if (!lock.path.isEmpty()) {
                chosen.append(lock);
            }
        }
        LfsLocks::of(m_root)->unlock(chosen, QApplication::activeWindow());
    });
    QAction *show = m_menu->addAction(i18nc("@action:inmenu Git LFS", "Show Locks…"));
    show->setObjectName(QStringLiteral("gitLfsShowLocks"));
    connect(show, &QAction::triggered, this, [this]() {
        LfsLocksWindow::open(m_root, QApplication::activeWindow());
    });
}

LfsActions::~LfsActions() = default;

QList<QAction *> LfsActions::actionsFor(const QString &root, const QStringList &newFiles, const QStringList &versionedFiles)
{
    m_root = root;
    QList<QAction *> actions;
    const QStringList paths = newFiles + versionedFiles;
    if (root.isEmpty() || paths.isEmpty()) {
        return actions;
    }
    const GitRepository repository(root);

    // All of one type, e.g. "*.psd". Only for binary files, otherwise every menu would have it.
    const QString pattern = GitRepository::typePattern(paths.constFirst());
    const bool oneType = !pattern.isEmpty() && std::all_of(paths.cbegin(), paths.cend(), [&pattern](const QString &path) {
        return GitRepository::typePattern(path) == pattern;
    });
    if (oneType && isBinary(QDir(root).filePath(paths.constFirst())) && repository.lfsFiles(paths).paths.isEmpty()
        && (versionedFiles.isEmpty() || repository.usesLfs()) && repository.lfsState() != GitRepository::LfsState::NotInstalled) {
        m_path = paths.constFirst();
        QString shown = QLatin1String("*.") + QFileInfo(m_path).suffix();
        m_storeType->setText(
            i18nc("@action:inmenu %1 is a pattern like *.psd", "Store All %1 in Git LFS", shown.replace(QLatin1Char('&'), QLatin1String("&&"))));
        m_storeType->setEnabled(!GitOperations::instance()->isRunning(root));
        actions.append(m_storeType);
    }
    if (QAction *menu = locksMenu(versionedFiles)) {
        actions.append(menu);
    }
    return actions;
}

QAction *LfsActions::locksMenu(const QStringList &files)
{
    LfsLocks *locks = LfsLocks::of(m_root);
    m_files = files.isEmpty() ? QStringList() : GitRepository(m_root).lfsFiles(files).paths;
    for (const QString &path : files) {
        if (!locks->lockOf(path).id.isEmpty() && !m_files.contains(path)) {
            m_files.append(path); // any file can be locked
        }
    }
    if (m_files.isEmpty()) {
        return nullptr;
    }
    locks->refreshIfOld(); // for the next time
    const auto locked = std::count_if(m_files.cbegin(), m_files.cend(), [locks](const QString &path) {
        return !locks->lockOf(path).id.isEmpty();
    });
    m_lock->setEnabled(locked < m_files.size());
    m_unlock->setEnabled(locked > 0 || !locks->isKnown());
    return m_menu->menuAction();
}

void LfsActions::storeType()
{
    const GitRepository repository(m_root);
    const QString root = m_root;
    const QString path = m_path;
    const QString type = QLatin1String("*.") + QFileInfo(path).suffix();
    QWidget *window = QApplication::activeWindow();
    const int versioned = repository.versionedFilesOfType(path);
    if (versioned > 0) {
        QMessageBox question(QMessageBox::Question,
                             i18nc("@title:window", "Git LFS"),
                             i18ncp("@info %2 is a pattern like *.psd",
                                    "%1 file %2 is versioned already. It counts as changed then, and moves to Git LFS with the next commit. "
                                    "The history keeps its size.",
                                    "%1 files %2 are versioned already. They count as changed then, and move to Git LFS with the next commit. "
                                    "The history keeps its size.",
                                    versioned,
                                    type),
                             QMessageBox::Cancel,
                             window);
        question.setTextFormat(Qt::PlainText);
        QPushButton *store = question.addButton(i18nc("@action:button", "Store in Git LFS"), QMessageBox::AcceptRole);
        question.setDefaultButton(store);
        question.exec();
        if (question.clickedButton() != store) {
            return;
        }
    }
    const QString error = repository.storeInLfs(path);
    const bool stored = !repository.lfsFiles({path}).paths.isEmpty();
    GitOperations::instance()->notifyChanged(
        root,
        stored ? i18nc("@info:status %1 is a pattern like *.psd", "All %1 are stored in Git LFS now. Commit .gitattributes together with them.", type)
               : QString());
    if (!error.isEmpty()) {
        QMessageBox::warning(window, i18nc("@title:window", "Git LFS"), error);
    }
}

#include "moc_lfsactions.cpp"
