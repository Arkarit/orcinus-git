/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "refdialogs.h"

#include "gitoperations.h"
#include "gitrepository.h"
#include "state.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace
{
/// A line that warns below the name; hidden at first.
QLabel *createWarning(const QString &text)
{
    auto *label = new QLabel(text);
    label->setObjectName(QStringLiteral("gitSameNameWarning"));
    label->setWordWrap(true);
    label->hide();
    return label;
}
}

NewBranchDialog::NewBranchDialog(const QString &root, const QString &base, QWidget *parent)
    : QDialog(parent)
    , m_root(root)
{
    setObjectName(QStringLiteral("gitNewBranchDialog"));
    setWindowTitle(i18nc("@title:window", "New Git Branch"));
    const GitRepository repository(root);
    auto *layout = new QFormLayout(this);
    m_name = new QLineEdit;
    m_name->setObjectName(QStringLiteral("gitNewBranchName"));
    m_name->setMinimumWidth(m_name->fontMetrics().averageCharWidth() * 40);
    layout->addRow(i18nc("@label:textbox", "Name:"), m_name);
    m_warning = createWarning(i18nc("@info", "⚠ A tag has this name already. Git allows it, but may then take one for the other."));
    layout->addRow(QString(), m_warning);

    m_base = new QComboBox;
    m_base->setObjectName(QStringLiteral("gitNewBranchBase"));
    const QString current = repository.currentBranch();
    m_base->addItem(current.isEmpty() ? i18nc("@item:inlistbox start of a new branch", "The current commit")
                                      : i18nc("@item:inlistbox start of a new branch, %1 is a branch", "The current commit (%1)", current),
                    QString());
    if (!base.isEmpty()) {
        m_base->addItem(base, base); // e.g. a commit of the log
        m_base->setCurrentIndex(1);
    }
    const QList<GitRepository::Branch> branches = repository.branches();
    for (const GitRepository::Branch &branch : branches) {
        if (!branch.current && branch.name != base) {
            m_base->addItem(QIcon::fromTheme(QStringLiteral("vcs-branch")), branch.name, branch.name);
        }
    }
    m_tags = repository.tags();
    for (const QString &tag : std::as_const(m_tags)) {
        if (tag != base) {
            m_base->addItem(QIcon::fromTheme(QStringLiteral("tag")), tag, tag);
        }
    }
    layout->addRow(i18nc("@label:listbox", "Start at:"), m_base);
    m_switch = new QCheckBox(i18nc("@option:check", "&Switch to the new branch"));
    m_switch->setObjectName(QStringLiteral("gitNewBranchSwitch"));
    m_switch->setChecked(true);
    layout->addRow(QString(), m_switch);
    auto *hint = new QLabel(i18nc("@info", "Your changes stay as they are."));
    hint->setEnabled(false);
    layout->addRow(QString(), hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_create = buttons->button(QDialogButtonBox::Ok);
    m_create->setText(i18nc("@action:button", "Create"));
    m_create->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    layout->addRow(buttons);
    connect(m_name, &QLineEdit::textChanged, this, &NewBranchDialog::updateButton);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    updateButton();
}

NewBranchDialog::~NewBranchDialog() = default;

void NewBranchDialog::setName(const QString &name)
{
    m_name->setText(name);
}

void NewBranchDialog::setBase(const QString &base)
{
    m_base->setCurrentIndex(std::max(0, m_base->findData(base)));
}

void NewBranchDialog::setSwitching(bool switching)
{
    m_switch->setChecked(switching);
}

void NewBranchDialog::updateButton()
{
    const QString name = m_name->text();
    m_create->setEnabled(!name.isEmpty() && GitRepository(m_root).isValidBranchName(name));
    m_warning->setVisible(m_tags.contains(name));
}

QString NewBranchDialog::create()
{
    const QString name = m_name->text();
    const QString base = m_base->currentData().toString();
    if (m_switch->isChecked()) {
        QStringList arguments{QStringLiteral("--create"), name};
        if (!base.isEmpty()) {
            arguments.append(base);
        }
        GitOperations::instance()->start(GitJob::Operation::SwitchBranch, m_root, arguments, parentWidget());
        return QString();
    }
    const QString error = GitRepository(m_root).createBranch(name, base);
    GitOperations::instance()->notifyChanged(m_root, error.isEmpty() ? i18nc("@info:status %1 is a branch", "Created the branch %1.", name) : QString());
    return error;
}

void NewBranchDialog::createBranch(const QString &root, QWidget *window, const QString &base)
{
    if (root.isEmpty() || GitOperations::instance()->isRunning(root)) {
        return;
    }
    NewBranchDialog dialog(root, base, window);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const QString error = dialog.create();
    if (!error.isEmpty()) {
        QMessageBox::warning(window, i18nc("@title:window", "New Git Branch"), error);
    }
}

NewTagDialog::NewTagDialog(const QString &root, const QString &commit, QWidget *parent)
    : QDialog(parent)
    , m_root(root)
    , m_commit(commit)
{
    setObjectName(QStringLiteral("gitNewTagDialog"));
    setWindowTitle(i18nc("@title:window", "New Git Tag"));
    const GitRepository repository(root);
    auto *layout = new QFormLayout(this);
    m_name = new QLineEdit;
    m_name->setObjectName(QStringLiteral("gitNewTagName"));
    m_name->setPlaceholderText(i18nc("@info:placeholder name of a tag", "e.g. v1.0"));
    m_name->setMinimumWidth(m_name->fontMetrics().averageCharWidth() * 40);
    layout->addRow(i18nc("@label:textbox", "Name:"), m_name);
    m_warning = createWarning(i18nc("@info", "⚠ A branch has this name already. Git allows it, but may then take one for the other."));
    layout->addRow(QString(), m_warning);
    const QList<GitRepository::Branch> branches = repository.branches();
    for (const GitRepository::Branch &branch : branches) {
        m_branches.append(branch.name);
    }
    m_message = new QPlainTextEdit;
    m_message->setObjectName(QStringLiteral("gitNewTagMessage"));
    m_message->setPlaceholderText(i18nc("@info:placeholder", "Optional"));
    m_message->setTabChangesFocus(true);
    m_message->setMaximumHeight(m_message->fontMetrics().lineSpacing() * 4 + 12);
    layout->addRow(i18nc("@label:textbox", "Message:"), m_message);
    const QString current = repository.currentBranch();
    auto *what = new QLabel(!commit.isEmpty()       ? i18nc("@info %1 is a commit", "Tags the commit %1.", commit.left(10))
                                : current.isEmpty() ? i18nc("@info", "Tags the current commit.")
                                                    : i18nc("@info %1 is a branch", "Tags the current commit of %1.", current));
    what->setEnabled(false);
    layout->addRow(QString(), what);

    m_remote = repository.defaultPushRemote();
    m_push =
        new QCheckBox(m_remote.isEmpty() ? i18nc("@option:check", "&Push the tag") : i18nc("@option:check %1 is a remote", "&Push the tag to %1", m_remote));
    m_push->setObjectName(QStringLiteral("gitNewTagPush"));
    m_push->setVisible(!m_remote.isEmpty());
    m_push->setChecked(!m_remote.isEmpty() && stateGroup(QStringLiteral("New Tag")).readEntry("Push", true));
    layout->addRow(QString(), m_push);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_create = buttons->button(QDialogButtonBox::Ok);
    m_create->setText(i18nc("@action:button", "Create Tag"));
    m_create->setIcon(QIcon::fromTheme(QStringLiteral("tag")));
    m_create->setEnabled(false);
    layout->addRow(buttons);
    connect(m_name, &QLineEdit::textChanged, this, [this](const QString &name) {
        m_create->setEnabled(GitRepository(m_root).isValidTagName(name));
        m_warning->setVisible(m_branches.contains(name));
    });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

NewTagDialog::~NewTagDialog() = default;

void NewTagDialog::setName(const QString &name)
{
    m_name->setText(name);
}

void NewTagDialog::setMessage(const QString &message)
{
    m_message->setPlainText(message);
}

void NewTagDialog::setPushing(bool pushing)
{
    m_push->setChecked(pushing);
}

QString NewTagDialog::create()
{
    const QString name = m_name->text();
    const QString error = GitRepository(m_root).createTag(name, m_message->toPlainText(), m_commit);
    if (!error.isEmpty()) {
        return error;
    }
    if (!m_remote.isEmpty()) {
        stateGroup(QStringLiteral("New Tag")).writeEntry("Push", m_push->isChecked());
    }
    if (m_push->isChecked() && !m_remote.isEmpty()) {
        GitOperations::instance()->start(GitJob::Operation::Push, m_root, {m_remote, QStringLiteral("refs/tags/") + name}, parentWidget());
    } else {
        GitOperations::instance()->notifyChanged(m_root, i18nc("@info:status %1 is a tag", "Created the tag %1.", name));
    }
    return QString();
}

void NewTagDialog::createTag(const QString &root, QWidget *window, const QString &commit)
{
    if (root.isEmpty() || GitOperations::instance()->isRunning(root)) {
        return;
    }
    NewTagDialog dialog(root, commit, window);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const QString error = dialog.create();
    if (!error.isEmpty()) {
        QMessageBox::warning(window, i18nc("@title:window", "New Git Tag"), error);
    }
}

#include "moc_refdialogs.cpp"
