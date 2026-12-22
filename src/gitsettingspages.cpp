/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitsettingspages.h"

#include "diffviewer.h"
#include "gitsettings.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QSpinBox>

namespace
{
// The entries of the diff programs that are not the name of one.
const QString Automatic = QStringLiteral("*automatic");
const QString OwnWindow = QStringLiteral("*own");

void choose(QComboBox *box, const QVariant &data)
{
    box->setCurrentIndex(qMax(0, box->findData(data)));
}
}

GitSettingsPage::GitSettingsPage(Parts parts, QWidget *parent)
    : Orcinus::SettingsPage(parent)
{
    const GitSettings *settings = GitSettings::instance();
    auto *layout = new QFormLayout(this);
    layout->setRowWrapPolicy(QFormLayout::WrapLongRows); // the settings dialog may be narrow

    if (parts.testFlag(General)) {
        m_diffProgram = new QComboBox(this);
        m_diffProgram->setObjectName(QStringLiteral("gitDiffProgram"));
        fillDiffPrograms();
        layout->addRow(i18nc("@label:listbox", "Compare files with:"), m_diffProgram);
        auto *diffHint = new QLabel(i18nc("@info", "A program chosen here is saved in your Git settings (diff.guitool). A repository can have its own."), this);
        diffHint->setWordWrap(true);
        diffHint->setEnabled(false);
        layout->addRow(QString(), diffHint);

        m_doubleClick = new QComboBox(this);
        m_doubleClick->setObjectName(QStringLiteral("gitDoubleClick"));
        m_doubleClick->addItem(i18nc("@item:inlistbox action of a double click", "Compare with Base"), int(GitSettings::DoubleClick::Compare));
        m_doubleClick->addItem(i18nc("@item:inlistbox action of a double click", "Show Changes as Unified Diff"), int(GitSettings::DoubleClick::UnifiedDiff));
        m_doubleClick->addItem(i18nc("@item:inlistbox action of a double click", "Open"), int(GitSettings::DoubleClick::Open));
        choose(m_doubleClick, int(settings->doubleClick()));
        layout->addRow(i18nc("@label:listbox", "Double click on a changed file:"), m_doubleClick);
        connect(m_diffProgram, &QComboBox::currentIndexChanged, this, &GitSettingsPage::changed);
        connect(m_doubleClick, &QComboBox::currentIndexChanged, this, &GitSettingsPage::changed);
    }

    if (parts.testFlag(Commit)) {
        m_commitFiles = new QComboBox(this);
        m_commitFiles->setObjectName(QStringLiteral("gitCommitScope"));
        m_commitFiles->addItem(i18nc("@item:inlistbox files in the commit dialog", "All changes, with these checked"), false);
        m_commitFiles->addItem(i18nc("@item:inlistbox files in the commit dialog", "Only these files"), true);
        choose(m_commitFiles, settings->commitOnlyChosen());
        layout->addRow(i18nc("@label:listbox", "Commit of selected files shows:"), m_commitFiles);
        m_commitShowsNew = new QCheckBox(i18nc("@option:check", "Show files that are not versioned"), this);
        m_commitShowsNew->setObjectName(QStringLiteral("gitCommitShowsNew"));
        m_commitShowsNew->setChecked(settings->commitShowsNew());
        layout->addRow(i18nc("@title:group", "Commit dialog:"), m_commitShowsNew);

        m_summaryLength = new QSpinBox(this);
        m_summaryLength->setObjectName(QStringLiteral("gitSummaryLength"));
        m_summaryLength->setRange(20, 500);
        m_summaryLength->setValue(settings->summaryLength());
        m_summaryLength->setSuffix(i18nc("@item:valuesuffix", " characters"));
        layout->addRow(i18nc("@label:spinbox", "Hint when the first line is longer than:"), m_summaryLength);
        connect(m_commitFiles, &QComboBox::currentIndexChanged, this, &GitSettingsPage::changed);
        connect(m_commitShowsNew, &QCheckBox::toggled, this, &GitSettingsPage::changed);
        connect(m_summaryLength, &QSpinBox::valueChanged, this, &GitSettingsPage::changed);
    }

    if (parts.testFlag(Lfs)) {
        m_largeFileSize = new QSpinBox(this);
        m_largeFileSize->setObjectName(QStringLiteral("gitLargeFileSize"));
        m_largeFileSize->setRange(0, 10000);
        m_largeFileSize->setSpecialValueText(i18nc("@item:inrange no warning about large files", "Never"));
        m_largeFileSize->setValue(settings->largeFileSize());
        m_largeFileSize->setSuffix(i18nc("@item:valuesuffix mebibytes", " MiB"));
        layout->addRow(i18nc("@label:spinbox", "Warn about files without Git LFS from:"), m_largeFileSize);
        connect(m_largeFileSize, &QSpinBox::valueChanged, this, &GitSettingsPage::changed);
    }
}

GitSettingsPage::~GitSettingsPage() = default;

void GitSettingsPage::fillDiffPrograms()
{
    const QString current = DiffViewer::userTool();
    QStringList programs = DiffViewer::installedTools();
    if (!current.isEmpty() && !programs.contains(current)) {
        programs.append(current); // one the user set in git
    }
    const QString first = DiffViewer::installedTools().value(0);
    m_diffProgram->addItem(first.isEmpty() ? i18nc("@item:inlistbox diff program", "Automatic (none is installed)")
                                           : i18nc("@item:inlistbox diff program, %1 is the one in use", "Automatic (%1)", first),
                           Automatic);
    for (const QString &program : std::as_const(programs)) {
        m_diffProgram->addItem(program, program);
    }
    m_diffProgram->addItem(i18nc("@item:inlistbox diff program", "No program, show the changes as text"), OwnWindow);
    choose(m_diffProgram, GitSettings::instance()->ownDiffWindow() ? OwnWindow : current.isEmpty() ? Automatic : current);
}

void GitSettingsPage::apply()
{
    GitSettings *settings = GitSettings::instance();
    if (m_commitFiles) {
        settings->setCommitOnlyChosen(m_commitFiles->currentData().toBool());
        settings->setCommitShowsNew(m_commitShowsNew->isChecked());
        settings->setSummaryLength(m_summaryLength->value());
    }
    if (m_largeFileSize) {
        settings->setLargeFileSize(m_largeFileSize->value());
    }
    if (!m_diffProgram) {
        return;
    }
    settings->setDoubleClick(GitSettings::DoubleClick(m_doubleClick->currentData().toInt()));
    const QString program = m_diffProgram->currentData().toString();
    settings->setOwnDiffWindow(program == OwnWindow);
    // Git's own setting only if it has to change.
    if (program != OwnWindow && program != (DiffViewer::userTool().isEmpty() ? Automatic : DiffViewer::userTool())) {
        const QString error = DiffViewer::setUserTool(program == Automatic ? QString() : program);
        if (!error.isEmpty()) {
            QMessageBox::warning(this, i18nc("@title:window", "Git"), i18nc("@info", "The diff program could not be saved in the Git settings:\n%1", error));
        }
    }
}

void GitSettingsPage::restoreDefaults()
{
    if (m_diffProgram) {
        choose(m_diffProgram, Automatic);
        choose(m_doubleClick, int(GitSettings::DoubleClick::Compare));
    }
    if (m_commitFiles) {
        choose(m_commitFiles, false);
        m_commitShowsNew->setChecked(true);
        m_summaryLength->setValue(GitSettings::DefaultSummaryLength);
    }
    if (m_largeFileSize) {
        m_largeFileSize->setValue(GitSettings::DefaultLargeFileSize);
    }
}

GitPanelSettingsPage::GitPanelSettingsPage(QWidget *parent)
    : Orcinus::SettingsPage(parent)
    , m_commitsShown(new QCheckBox(i18nc("@option:check", "Show the last commits"), this))
    , m_commitCount(new QSpinBox(this))
    , m_commitsShownBefore(GitSettings::instance()->commitsShown())
    , m_linkFiles(new QComboBox(this))
    , m_linkFilesBefore(int(GitSettings::instance()->linkFiles()))
{
    auto *layout = new QFormLayout(this);
    layout->setRowWrapPolicy(QFormLayout::WrapLongRows); // the settings dialog may be narrow
    layout->setContentsMargins(0, 0, 0, 0);
    m_linkFiles->setObjectName(QStringLiteral("gitLinkFiles"));
    m_linkFiles->addItem(i18nc("@item:inlistbox link the selected files with the file view", "No"), int(GitSettings::LinkFiles::No));
    m_linkFiles->addItem(i18nc("@item:inlistbox link the selected files with the file view", "Go to the folder"), int(GitSettings::LinkFiles::Folder));
    m_linkFiles->addItem(i18nc("@item:inlistbox link the selected files with the file view", "Expand folders"), int(GitSettings::LinkFiles::Expand));
    m_linkFiles->addItem(i18nc("@item:inlistbox link the selected files with the file view", "Expand and collapse folders"),
                         int(GitSettings::LinkFiles::ExpandAndCollapse));
    choose(m_linkFiles, m_linkFilesBefore);
    m_linkFiles->setToolTip(i18nc("@info:tooltip",
                                  "Files selected in the panel are also selected in the file view, and the other way round. "
                                  "Only folders that were expanded this way are collapsed again."));
    layout->addRow(i18nc("@label:listbox", "Link files with the view:"), m_linkFiles);
    m_commitsShown->setObjectName(QStringLiteral("gitCommitsShown"));
    m_commitsShown->setChecked(m_commitsShownBefore);
    layout->addRow(m_commitsShown);
    m_commitCount->setObjectName(QStringLiteral("gitCommitCount"));
    m_commitCount->setRange(1, 500);
    m_commitCount->setValue(GitSettings::instance()->commitCount());
    layout->addRow(i18nc("@label:spinbox", "Number of commits:"), m_commitCount);

    connect(m_commitsShown, &QCheckBox::toggled, this, &GitPanelSettingsPage::changed);
    connect(m_commitCount, &QSpinBox::valueChanged, this, &GitPanelSettingsPage::changed);
    connect(m_linkFiles, &QComboBox::currentIndexChanged, this, &GitPanelSettingsPage::changed);
    // The buttons in the panel change them as well, also while this page is open.
    connect(GitSettings::instance(), &GitSettings::changed, this, [this]() {
        const bool shown = GitSettings::instance()->commitsShown();
        if (shown != m_commitsShownBefore && m_commitsShown->isChecked() == m_commitsShownBefore) {
            const QSignalBlocker blocker(m_commitsShown);
            m_commitsShown->setChecked(shown);
        }
        m_commitsShownBefore = shown;
        const int link = int(GitSettings::instance()->linkFiles());
        if (link != m_linkFilesBefore && m_linkFiles->currentData().toInt() == m_linkFilesBefore) {
            const QSignalBlocker blocker(m_linkFiles);
            choose(m_linkFiles, link);
        }
        m_linkFilesBefore = link;
    });
}

GitPanelSettingsPage::~GitPanelSettingsPage() = default;

void GitPanelSettingsPage::apply()
{
    // Read first: each saved value updates this page.
    const auto link = GitSettings::LinkFiles(m_linkFiles->currentData().toInt());
    GitSettings::instance()->setCommitsShown(m_commitsShown->isChecked());
    GitSettings::instance()->setCommitCount(m_commitCount->value());
    GitSettings::instance()->setLinkFiles(link);
}

void GitPanelSettingsPage::restoreDefaults()
{
    m_commitsShown->setChecked(false);
    m_commitCount->setValue(GitSettings::DefaultCommitCount);
    choose(m_linkFiles, int(GitSettings::LinkFiles::Expand));
}

#include "moc_gitsettingspages.cpp"
