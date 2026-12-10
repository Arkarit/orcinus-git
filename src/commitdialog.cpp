/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "commitdialog.h"

#include "gitrepository.h"

#include <KLocalizedString>

#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace
{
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
        return i18nc("@item:intable git file state", "modified");
    }
}
}

CommitDialog::CommitDialog(const QString &root, QWidget *parent)
    : QDialog(parent)
    , m_root(root)
{
    const GitRepository repository(root);
    const QString branch = repository.currentBranch();
    setWindowTitle(i18nc("@title:window", "Git Commit – %1", QDir(root).dirName()));

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(branch.isEmpty() ? i18nc("@label", "Not on a branch (detached HEAD)")
                                                  : i18nc("@label %1 is a branch name", "Commit to branch <b>%1</b>", branch.toHtmlEscaped())));

    layout->addWidget(new QLabel(i18nc("@label:listbox", "Changes:")));
    m_files = new QListWidget;
    QList<GitStatus::Entry> entries = repository.status().entries();
    std::sort(entries.begin(), entries.end(), [](const GitStatus::Entry &a, const GitStatus::Entry &b) {
        return a.path < b.path;
    });
    for (const GitStatus::Entry &entry : std::as_const(entries)) {
        if (entry.version == KVersionControlPlugin::IgnoredVersion || entry.version == KVersionControlPlugin::ConflictingVersion) {
            continue;
        }
        auto *item = new QListWidgetItem(QStringLiteral("%1   (%2)").arg(entry.path, stateText(entry)), m_files);
        item->setData(Qt::UserRole, entry.path);
        item->setCheckState(entry.untracked ? Qt::Unchecked : Qt::Checked);
    }
    layout->addWidget(m_files, 1);

    layout->addWidget(new QLabel(i18nc("@label:textbox", "Message:")));
    m_message = new QPlainTextEdit;
    m_message->setTabChangesFocus(true);
    layout->addWidget(m_message, 1);

    m_error = new QLabel;
    m_error->setWordWrap(true);
    m_error->setTextFormat(Qt::PlainText);
    m_error->setVisible(false);
    layout->addWidget(m_error);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_buttons->button(QDialogButtonBox::Ok)->setText(i18nc("@action:button", "Commit"));
    m_buttons->button(QDialogButtonBox::Ok)->setIcon(QIcon::fromTheme(QStringLiteral("vcs-commit")));
    connect(m_buttons, &QDialogButtonBox::accepted, this, &CommitDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &CommitDialog::reject);
    layout->addWidget(m_buttons);

    connect(m_files, &QListWidget::itemChanged, this, &CommitDialog::updateCommitButton);
    connect(m_message, &QPlainTextEdit::textChanged, this, &CommitDialog::updateCommitButton);
    updateCommitButton();
    m_message->setFocus();
    resize(600, 500);
}

QStringList CommitDialog::checkedPaths() const
{
    QStringList paths;
    for (int i = 0; i < m_files->count(); ++i) {
        if (m_files->item(i)->checkState() == Qt::Checked) {
            paths.append(m_files->item(i)->data(Qt::UserRole).toString());
        }
    }
    return paths;
}

void CommitDialog::setMessage(const QString &message)
{
    m_message->setPlainText(message);
}

void CommitDialog::setChecked(const QString &path, bool checked)
{
    for (int i = 0; i < m_files->count(); ++i) {
        if (m_files->item(i)->data(Qt::UserRole).toString() == path) {
            m_files->item(i)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        }
    }
}

QString CommitDialog::committedSummary() const
{
    return i18ncp("@info", "%1 file", "%1 files", m_committedCount);
}

void CommitDialog::updateCommitButton()
{
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(!checkedPaths().isEmpty() && !m_message->toPlainText().trimmed().isEmpty());
}

void CommitDialog::accept()
{
    const QStringList paths = checkedPaths();
    const QString error = GitRepository(m_root).commit(paths, m_message->toPlainText());
    if (!error.isEmpty()) {
        m_error->setText(i18nc("@info", "The commit failed:\n%1", error));
        m_error->setVisible(true);
        return;
    }
    m_committedCount = paths.size();
    QDialog::accept();
}

#include "moc_commitdialog.cpp"
