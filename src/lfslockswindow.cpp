/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "lfslockswindow.h"

#include "lfslocks.h"

#include <KLocalizedString>

#include <QApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

LfsLocksWindow *LfsLocksWindow::open(const QString &root, QWidget *window)
{
    const QWidgetList widgets = QApplication::topLevelWidgets();
    for (QWidget *widget : widgets) {
        auto *shown = qobject_cast<LfsLocksWindow *>(widget);
        if (shown && shown->m_locks->root() == root && shown->isVisible()) {
            shown->raise();
            shown->activateWindow();
            shown->m_locks->refresh();
            return shown;
        }
    }
    auto *shown = new LfsLocksWindow(root, window);
    shown->show();
    return shown;
}

LfsLocksWindow::LfsLocksWindow(const QString &root, QWidget *window)
    : QDialog(window)
    , m_locks(LfsLocks::of(root))
    , m_list(new QTreeWidget)
    , m_state(new QLabel)
{
    setObjectName(QStringLiteral("gitLfsLocksWindow"));
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(i18nc("@title:window %1 is the folder name of a repository", "%1 – Git LFS Locks", QDir(root).dirName()));

    auto *layout = new QVBoxLayout(this);
    m_list->setObjectName(QStringLiteral("gitLfsLocks"));
    m_list->setHeaderLabels({i18nc("@title:column", "File"), i18nc("@title:column of a lock", "Owner"), i18nc("@title:column", "Locked Since")});
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setAllColumnsShowFocus(true);
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_list->setTextElideMode(Qt::ElideMiddle);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    layout->addWidget(m_list);
    m_state->setObjectName(QStringLiteral("gitLfsLocksState"));
    m_state->setWordWrap(true);
    m_state->setTextFormat(Qt::PlainText);
    m_state->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_state);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    m_unlock = buttons->addButton(i18nc("@action:button", "Unlock"), QDialogButtonBox::ActionRole);
    m_unlock->setObjectName(QStringLiteral("gitLfsUnlock"));
    m_unlock->setIcon(QIcon::fromTheme(QStringLiteral("object-unlocked")));
    m_refresh = buttons->addButton(i18nc("@action:button", "Refresh"), QDialogButtonBox::ActionRole);
    m_refresh->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh")));
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_refresh, &QPushButton::clicked, m_locks, &LfsLocks::refresh);
    connect(m_unlock, &QPushButton::clicked, this, [this]() {
        const QStringList ids = selectedIds();
        QList<GitRepository::LfsLock> chosen;
        const QList<GitRepository::LfsLock> all = m_locks->locks();
        for (const GitRepository::LfsLock &lock : all) {
            if (ids.contains(lock.id)) {
                chosen.append(lock);
            }
        }
        m_locks->unlock(chosen, this);
    });
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &LfsLocksWindow::updateButtons);
    connect(m_locks, &LfsLocks::changed, this, &LfsLocksWindow::update);
    resize(700, 400);
    m_locks->refresh();
    update();
}

QStringList LfsLocksWindow::selectedIds() const
{
    QStringList ids;
    const QList<QTreeWidgetItem *> items = m_list->selectedItems();
    for (const QTreeWidgetItem *item : items) {
        ids.append(item->data(0, Qt::UserRole).toString());
    }
    return ids;
}

void LfsLocksWindow::update()
{
    const QStringList selected = selectedIds();
    const QList<GitRepository::LfsLock> locks = m_locks->locks();
    {
        const QSignalBlocker blocker(m_list);
        m_list->clear();
        for (const GitRepository::LfsLock &lock : locks) {
            auto *item = new QTreeWidgetItem(m_list,
                                             {lock.path,
                                              lock.ours ? i18nc("@item the owner of a lock, %1 is the name of the user", "%1 (you)", lock.owner) : lock.owner,
                                              QLocale().toString(lock.time.toLocalTime(), QLocale::ShortFormat)});
            item->setData(0, Qt::UserRole, lock.id);
            item->setToolTip(0, lock.path.toHtmlEscaped());
            item->setSelected(selected.contains(lock.id));
        }
    }
    // Never "no locks" if the server was not asked: somebody might rely on it.
    if (m_locks->isBusy()) {
        m_state->setText(i18nc("@info:status", "Asking the server…"));
    } else if (!m_locks->error().isEmpty()) {
        m_state->setText(i18nc("@info", "The server could not be asked, this is the last known state.\n%1", m_locks->error()));
    } else if (locks.isEmpty()) {
        m_state->setText(i18nc("@info:status", "No file is locked."));
    } else {
        m_state->setText(i18ncp("@info:status", "%1 file is locked.", "%1 files are locked.", int(locks.size())));
    }
    updateButtons();
}

void LfsLocksWindow::updateButtons()
{
    const QStringList ids = selectedIds();
    const QList<GitRepository::LfsLock> locks = m_locks->locks();
    const bool others = std::any_of(locks.cbegin(), locks.cend(), [&ids](const GitRepository::LfsLock &lock) {
        return !lock.ours && ids.contains(lock.id);
    });
    m_unlock->setText(others ? i18nc("@action:button", "Force Unlock…") : i18nc("@action:button", "Unlock"));
    m_unlock->setEnabled(!ids.isEmpty() && !m_locks->isBusy());
    m_refresh->setEnabled(!m_locks->isBusy());
}

#include "moc_lfslockswindow.cpp"
