/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitsettings.h"
#include "commitdialog.h"
#include "commitdraft.h"
#include "diffviewer.h"
#include "gitfilelist.h"
#include "gitpanel.h"
#include "gitsettingspages.h"
#include "gitwindowextension.h"
#include "gitwindowplugin.h"
#include "testrepository.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTest>
#include <QToolButton>
#include <QTreeWidget>

// The settings, their pages in Orcinus, and what they change.
class GitSettingsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void testPlugin();
    void testLinkFiles();
    void testPage();
    void testApplyWithoutChanges();
    void testDiffProgram();
    void testDiffProgramOfTheUser();
    void testDoubleClick();
    void testCommitOnlyChosen();
    void testCommitKeepsStagedFilesVisible();
    void testCommitWithoutNewFiles();
    void testSummaryLength();
    void testPanel();

private:
    static void choose(QComboBox *box, const QVariant &data);
    static QStringList listed(const CommitDialog &dialog);
    QByteArray gitConfig() const;

    QTemporaryDir m_dir;
    std::unique_ptr<TestRepository> m_repo;
};

void GitSettingsTest::initTestCase()
{
    isolateGit();
    QVERIFY(m_dir.isValid());
}

void GitSettingsTest::init()
{
    // The user's git settings, for this test only.
    const QString file = m_dir.filePath(QStringLiteral("gitconfig"));
    QFile::remove(file);
    qputenv("GIT_CONFIG_GLOBAL", file.toUtf8());

    GitSettingsPage page;
    page.restoreDefaults();
    page.apply();
    GitPanelSettingsPage panelPage;
    panelPage.restoreDefaults();
    panelPage.apply();

    m_repo = std::make_unique<TestRepository>();
    m_repo->write(QStringLiteral("a.txt"), "a\n");
    m_repo->write(QStringLiteral("b.txt"), "b\n");
    m_repo->commitAll("start");
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
}

void GitSettingsTest::choose(QComboBox *box, const QVariant &data)
{
    QVERIFY(box->findData(data) >= 0);
    box->setCurrentIndex(box->findData(data));
}

QStringList GitSettingsTest::listed(const CommitDialog &dialog)
{
    auto *list = dialog.findChild<GitFileList *>();
    list->selectAll();
    return list->selectedPaths();
}

QByteArray GitSettingsTest::gitConfig() const
{
    QFile file(m_dir.filePath(QStringLiteral("gitconfig")));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void GitSettingsTest::testPlugin()
{
    GitWindowPlugin plugin;
    QVERIFY(plugin.hasSettings());
    QWidget parent;
    const QList<Orcinus::SettingsPage *> pages = plugin.createSettingsPages(&parent);
    QCOMPARE(pages.size(), 3);
    QCOMPARE(pages.at(0)->title(), QStringLiteral("General"));
    QVERIFY(pages.at(0)->findChild<QComboBox *>(QStringLiteral("gitDiffProgram")));
    QVERIFY(!pages.at(0)->findChild<QSpinBox *>(QStringLiteral("gitLargeFileSize")));
    QCOMPARE(pages.at(2)->title(), QStringLiteral("Git LFS"));
    QVERIFY(pages.at(2)->findChild<QSpinBox *>(QStringLiteral("gitLargeFileSize")));
    FakeContext context;
    GitWindowExtension extension(&context);
    QVERIFY(qobject_cast<GitPanelSettingsPage *>(extension.createPanelSettingsPage(QStringLiteral("workbench"), &parent)));
    QVERIFY(!extension.createPanelSettingsPage(QStringLiteral("other"), &parent));
}

void GitSettingsTest::testLinkFiles()
{
    GitSettings *settings = GitSettings::instance();
    QCOMPARE(settings->linkFiles(), GitSettings::LinkFiles::Expand);
    GitPanelSettingsPage page;
    auto *box = page.findChild<QComboBox *>(QStringLiteral("gitLinkFiles"));
    // The number of commits is changed as well: saving one value must not reset the other.
    page.findChild<QSpinBox *>(QStringLiteral("gitCommitCount"))->setValue(7);
    choose(box, int(GitSettings::LinkFiles::ExpandAndCollapse));
    page.apply();
    QCOMPARE(settings->linkFiles(), GitSettings::LinkFiles::ExpandAndCollapse);
    QCOMPARE(settings->commitCount(), 7);
    // The button in the panel, while the page is open.
    settings->setFilesLinked(false);
    QCOMPARE(box->currentData().toInt(), int(GitSettings::LinkFiles::No));
    settings->setFilesLinked(true);
    QCOMPARE(box->currentData().toInt(), int(GitSettings::LinkFiles::ExpandAndCollapse));
    page.restoreDefaults();
    page.apply();
    QCOMPARE(settings->linkFiles(), GitSettings::LinkFiles::Expand);
}

void GitSettingsTest::testPage()
{
    const GitSettings *settings = GitSettings::instance();
    QSignalSpy saved(settings, &GitSettings::changed);
    {
        GitSettingsPage page;
        QSignalSpy changed(&page, &Orcinus::SettingsPage::changed);
        choose(page.findChild<QComboBox *>(QStringLiteral("gitDoubleClick")), int(GitSettings::DoubleClick::Open));
        choose(page.findChild<QComboBox *>(QStringLiteral("gitCommitScope")), true);
        page.findChild<QCheckBox *>(QStringLiteral("gitCommitShowsNew"))->setChecked(false);
        page.findChild<QSpinBox *>(QStringLiteral("gitSummaryLength"))->setValue(50);
        page.findChild<QSpinBox *>(QStringLiteral("gitLargeFileSize"))->setValue(0);
        QCOMPARE(changed.count(), 5);
        if (const QString file = qEnvironmentVariable("ORCINUS_GIT_SCREENSHOT"); !file.isEmpty()) {
            QVERIFY(page.grab().save(file));
        }
        QCOMPARE(saved.count(), 0);
        page.apply();
    }
    QCOMPARE(saved.count(), 5);
    QCOMPARE(settings->doubleClick(), GitSettings::DoubleClick::Open);
    QVERIFY(settings->commitOnlyChosen());
    QVERIFY(!settings->commitShowsNew());
    QCOMPARE(settings->summaryLength(), 50);
    QCOMPARE(settings->largeFileSize(), 0);

    GitSettingsPage page;
    QCOMPARE(page.findChild<QComboBox *>(QStringLiteral("gitDoubleClick"))->currentData().toInt(), int(GitSettings::DoubleClick::Open));
    QCOMPARE(page.findChild<QSpinBox *>(QStringLiteral("gitSummaryLength"))->value(), 50);
    page.restoreDefaults();
    QCOMPARE(settings->summaryLength(), 50); // not yet
    page.apply();
    QCOMPARE(settings->summaryLength(), 72);
    QCOMPARE(settings->largeFileSize(), 50);
    QCOMPARE(settings->doubleClick(), GitSettings::DoubleClick::Compare);
    QVERIFY(!settings->commitOnlyChosen() && settings->commitShowsNew());
}

void GitSettingsTest::testApplyWithoutChanges()
{
    QSignalSpy saved(GitSettings::instance(), &GitSettings::changed);
    GitSettingsPage page;
    page.apply();
    GitPanelSettingsPage panelPage;
    panelPage.apply();
    QCOMPARE(saved.count(), 0);
    QCOMPARE(gitConfig(), QByteArray()); // git's settings are not touched
}

void GitSettingsTest::testDiffProgram()
{
    // Two programs are "installed".
    const QByteArray path = qgetenv("PATH");
    QTemporaryDir bin;
    for (const QString &name : {QStringLiteral("meld"), QStringLiteral("kdiff3")}) {
        QVERIFY(QFile::link(QStringLiteral("/bin/true"), bin.filePath(name)));
    }
    qputenv("PATH", QByteArray(bin.path().toUtf8() + ':' + path));
    const auto restore = qScopeGuard([&path]() {
        qputenv("PATH", path);
    });
    QVERIFY(DiffViewer::installedTools().contains(QLatin1String("meld")));
    const QString automatic = DiffViewer::tool(m_repo->root());
    QCOMPARE(automatic, DiffViewer::installedTools().constFirst());

    GitSettingsPage page;
    auto *box = page.findChild<QComboBox *>(QStringLiteral("gitDiffProgram"));
    QCOMPARE(box->currentIndex(), 0);
    choose(box, QStringLiteral("kdiff3"));
    page.apply();
    QCOMPARE(DiffViewer::userTool(), QStringLiteral("kdiff3"));
    QCOMPARE(DiffViewer::tool(m_repo->root()), QStringLiteral("kdiff3"));

    // No program: the text window. The choice in git stays for other uses.
    box->setCurrentIndex(box->count() - 1);
    page.apply();
    QCOMPARE(DiffViewer::tool(m_repo->root()), QString());
    QCOMPARE(DiffViewer::userTool(), QStringLiteral("kdiff3"));

    page.restoreDefaults();
    page.apply();
    QCOMPARE(DiffViewer::userTool(), QString());
    QCOMPARE(DiffViewer::tool(m_repo->root()), automatic);
}

void GitSettingsTest::testDiffProgramOfTheUser()
{
    // One we do not know, and one for the terminal, which is not ours to remove.
    m_repo->git("config --global diff.guitool mine");
    m_repo->git("config --global diff.tool vimdiff");
    GitSettingsPage page;
    auto *box = page.findChild<QComboBox *>(QStringLiteral("gitDiffProgram"));
    QCOMPARE(box->currentData().toString(), QStringLiteral("mine"));
    page.restoreDefaults();
    page.apply();
    QCOMPARE(m_repo->git("config --global --get diff.guitool", true), QString());
    QCOMPARE(m_repo->git("config --global --get diff.tool"), QStringLiteral("vimdiff"));
}

void GitSettingsTest::testDoubleClick()
{
    GitSettings::instance()->setDoubleClick(GitSettings::DoubleClick::UnifiedDiff);
    GitFileList list(GitFileList::Form::Full, QStringLiteral("test"));
    list.setFiles(m_repo->root(), GitRepository(m_repo->root()).changes(GitRepository::NewFolders::WithFiles).sortedEntries());
    list.setCurrentPath(QStringLiteral("a.txt"));
    QTest::keyClick(&list, Qt::Key_Return);
    const auto *window = list.findChild<QDialog *>(QStringLiteral("gitDiffWindow"));
    QVERIFY(window);
    QTRY_VERIFY(window->findChild<QPlainTextEdit *>()->toPlainText().contains(QLatin1String("+changed")));

    // The menu shows it in bold.
    const auto defaultAction = [&list]() {
        QMenu menu;
        list.fillContextMenu(&menu);
        return menu.defaultAction() ? menu.defaultAction()->objectName() : QString();
    };
    QCOMPARE(defaultAction(), QStringLiteral("unifiedDiff"));
    GitSettings::instance()->setDoubleClick(GitSettings::DoubleClick::Open);
    QCOMPARE(defaultAction(), QStringLiteral("open"));
    GitSettings::instance()->setDoubleClick(GitSettings::DoubleClick::Compare);
    QCOMPARE(defaultAction(), QStringLiteral("compare"));
    // A new file can only be opened.
    GitSettings::instance()->setDoubleClick(GitSettings::DoubleClick::UnifiedDiff);
    list.setSelectedPaths({QStringLiteral("new.txt")});
    QCOMPARE(defaultAction(), QStringLiteral("open"));
}

void GitSettingsTest::testCommitOnlyChosen()
{
    const QStringList all{QStringLiteral("a.txt"), QStringLiteral("b.txt"), QStringLiteral("new.txt")};
    {
        CommitDialog dialog(m_repo->root(), nullptr, {QStringLiteral("a.txt")});
        QCOMPARE(listed(dialog), all);
        QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("gitCommitHidden"))->isHidden());
    }
    GitSettings::instance()->setCommitOnlyChosen(true);
    {
        CommitDialog dialog(m_repo->root());
        QCOMPARE(listed(dialog), all); // not opened for some files
    }
    CommitDialog dialog(m_repo->root(), nullptr, {QStringLiteral("a.txt")});
    QCOMPARE(listed(dialog), QStringList{QStringLiteral("a.txt")});
    auto *hidden = dialog.findChild<QLabel *>(QStringLiteral("gitCommitHidden"));
    QVERIFY(!hidden->isHidden());
    QVERIFY(hidden->text().contains(QLatin1Char('2')));
    Q_EMIT hidden->linkActivated(QString());
    QCOMPARE(listed(dialog), all);
    QVERIFY(hidden->isHidden());
    // The files that appear are not part of the commit by themselves.
    QCOMPARE(dialog.draft()->checkedPaths(), QStringList{QStringLiteral("a.txt")});
}

void GitSettingsTest::testCommitKeepsStagedFilesVisible()
{
    GitSettings::instance()->setCommitOnlyChosen(true);
    m_repo->git("add b.txt");
    CommitDialog dialog(m_repo->root(), nullptr, {QStringLiteral("a.txt")});
    QCOMPARE(listed(dialog), QStringList({QStringLiteral("a.txt"), QStringLiteral("b.txt")}));
    QCOMPARE(dialog.draft()->checkedPaths(), QStringList{QStringLiteral("a.txt")});
}

void GitSettingsTest::testCommitWithoutNewFiles()
{
    GitSettings::instance()->setCommitShowsNew(false);
    const QStringList versioned{QStringLiteral("a.txt"), QStringLiteral("b.txt")};
    CommitDialog dialog(m_repo->root());
    QCOMPARE(listed(dialog), versioned);
    // But if it was opened for one, it is there.
    CommitDialog chosen(m_repo->root(), nullptr, {QStringLiteral("new.txt")});
    QCOMPARE(listed(chosen), versioned + QStringList{QStringLiteral("new.txt")});
    QCOMPARE(chosen.draft()->checkedPaths(), QStringList{QStringLiteral("new.txt")});
}

void GitSettingsTest::testSummaryLength()
{
    CommitDialog dialog(m_repo->root());
    const auto *hint = dialog.findChild<QLabel *>(QStringLiteral("gitCommitHint"));
    dialog.draft()->setMessage(QString(60, QLatin1Char('x')));
    QVERIFY(!hint->text().contains(QLatin1String("60")));
    GitSettings::instance()->setSummaryLength(50);
    dialog.draft()->setMessage(QString(61, QLatin1Char('x')));
    QVERIFY(hint->text().contains(QLatin1String("61")) && hint->text().contains(QLatin1String("50")));
}

void GitSettingsTest::testPanel()
{
    for (int i = 0; i < 5; ++i) {
        m_repo->git("commit -q --allow-empty -m more");
    }
    FakeContext context;
    GitPanel panel(&context, {});
    GitPanel otherWindow(&context, {});
    panel.widget()->show();
    panel.activate();
    panel.setRepository(m_repo->root(), m_repo->root());
    const auto *commits = panel.widget()->findChild<QTreeWidget *>(QStringLiteral("gitCommits"));
    auto *toggle = panel.widget()->findChild<QToolButton *>(QStringLiteral("gitCommitsToggle"));
    QTRY_COMPARE(commits->topLevelItemCount(), 6);
    QVERIFY(!toggle->isChecked()); // the files come first
    toggle->click();

    GitPanelSettingsPage page;
    auto *shown = page.findChild<QCheckBox *>(QStringLiteral("gitCommitsShown"));
    page.findChild<QSpinBox *>(QStringLiteral("gitCommitCount"))->setValue(3);
    page.apply();
    QTRY_COMPARE(commits->topLevelItemCount(), 3); // at once

    // The button in one panel: the other window and the open page follow.
    toggle->click();
    QVERIFY(commits->isHidden());
    QVERIFY(otherWindow.widget()->findChild<QTreeWidget *>(QStringLiteral("gitCommits"))->isHidden());
    QVERIFY(!shown->isChecked());
    shown->setChecked(true);
    page.apply();
    QVERIFY(!commits->isHidden());
    QVERIFY(toggle->isChecked());
}

QTEST_MAIN(GitSettingsTest)

#include "gitsettingstest.moc"
