/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "workingtreewindow.h"
#include "commitlist.h"
#include "gitfilelist.h"
#include "gitoperations.h"
#include "testrepository.h"

#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

/// The window "Working Tree" and the list of the last commits.
class WorkingTreeWindowTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void testContent();
    void testFolders();
    void testOptions();
    void testFilter();
    void testFollowsTheRepository();
    void testIgnoredFiles();
    void testOneWindowPerRepository();
    void testLabelsOfCommits();
    void testAge();

private:
    static QStringList shown(const QWidget &window);

    std::unique_ptr<TestRepository> m_repo;
};

void WorkingTreeWindowTest::initTestCase()
{
    isolateGit();
}

void WorkingTreeWindowTest::init()
{
    QFile::remove(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/orcinus-gitstaterc"));
    m_repo = std::make_unique<TestRepository>();
    m_repo->write(QStringLiteral(".gitignore"), "*.log\n");
    m_repo->write(QStringLiteral("a.txt"), "1\n2\n");
    m_repo->write(QStringLiteral("src/b.txt"), "1\n2\n");
    m_repo->write(QStringLiteral("src2/c.txt"), "1\n2\n");
    m_repo->commitAll("start");
    m_repo->write(QStringLiteral("a.txt"), "1\n2\n3\n");
    m_repo->write(QStringLiteral("src/b.txt"), "1\n");
    m_repo->write(QStringLiteral("src2/c.txt"), "other\n2\n");
    m_repo->write(QStringLiteral("src/new/x.txt"), "x\n");
    m_repo->write(QStringLiteral("debug.log"), "x\n");
}

QStringList WorkingTreeWindowTest::shown(const QWidget &window)
{
    const QAbstractItemModel *model = window.findChild<GitFileList *>()->model();
    QStringList paths;
    for (int group = 0; group < model->rowCount(); ++group) {
        const QModelIndex parent = model->index(group, 0);
        for (int row = 0; row < model->rowCount(parent); ++row) {
            paths.append(model->index(row, 0, parent).data().toString());
        }
    }
    return paths;
}

void WorkingTreeWindowTest::testContent()
{
    WorkingTreeWindow window(m_repo->root(), {}, nullptr);
    QSignalSpy updated(&window, &WorkingTreeWindow::updated);
    QVERIFY(updated.wait());
    QCOMPARE(shown(window), QStringList({QStringLiteral("a.txt"), QStringLiteral("src/b.txt"), QStringLiteral("src2/c.txt"), QStringLiteral("src/new/")}));
    QVERIFY(window.findChild<QLabel *>(QStringLiteral("gitWindowBranch"))->text().contains(QLatin1String("<b>main</b>")));
    const auto *summary = window.findChild<QLabel *>(QStringLiteral("gitSummary"));
    QTRY_VERIFY2(summary->text().startsWith(QStringLiteral("Lines: +2 −2")), qPrintable(summary->text()));
    QVERIFY(summary->text().contains(QLatin1String("Modified 3, added 0, deleted 0, renamed 0, conflicts 0, untracked 1")));
    QVERIFY(!window.findChild<QCheckBox *>(QStringLiteral("gitWholeProject"))->isEnabled());
}

void WorkingTreeWindowTest::testFolders()
{
    // Not the folder with a similar name.
    WorkingTreeWindow window(m_repo->root(), {QStringLiteral("src/")}, nullptr);
    QSignalSpy updated(&window, &WorkingTreeWindow::updated);
    QVERIFY(updated.wait());
    QCOMPARE(shown(window), QStringList({QStringLiteral("src/b.txt"), QStringLiteral("src/new/")}));
    auto *whole = window.findChild<QCheckBox *>(QStringLiteral("gitWholeProject"));
    QVERIFY(whole->isEnabled() && !whole->isChecked());
    whole->setChecked(true);
    QCOMPARE(shown(window).size(), 4);

    // Below a folder that git reports as a whole.
    WorkingTreeWindow deep(m_repo->root(), {QStringLiteral("src/new/x.txt")}, nullptr);
    QSignalSpy deepUpdated(&deep, &WorkingTreeWindow::updated);
    QVERIFY(deepUpdated.wait());
    QCOMPARE(shown(deep), QStringList{QStringLiteral("src/new/")});
}

void WorkingTreeWindowTest::testOptions()
{
    {
        WorkingTreeWindow window(m_repo->root(), {}, nullptr);
        QSignalSpy updated(&window, &WorkingTreeWindow::updated);
        QVERIFY(updated.wait());
        auto *showNew = window.findChild<QCheckBox *>(QStringLiteral("gitShowNew"));
        QVERIFY(showNew->text().contains(QLatin1String("untracked")) && showNew->text().contains(QLatin1String("(1)")));
        showNew->setChecked(false);
        QCOMPARE(shown(window).size(), 3);
        window.findChild<QCheckBox *>(QStringLiteral("gitShowIgnored"))->setChecked(true);
        QTRY_VERIFY(shown(window).contains(QLatin1String("debug.log")));
    }
    // Remembered for the next window.
    WorkingTreeWindow window(m_repo->root(), {}, nullptr);
    QSignalSpy updated(&window, &WorkingTreeWindow::updated);
    QVERIFY(updated.wait());
    QCOMPARE(shown(window), QStringList({QStringLiteral("a.txt"), QStringLiteral("src/b.txt"), QStringLiteral("src2/c.txt"), QStringLiteral("debug.log")}));
}

void WorkingTreeWindowTest::testFilter()
{
    WorkingTreeWindow window(m_repo->root(), {}, nullptr);
    QSignalSpy updated(&window, &WorkingTreeWindow::updated);
    QVERIFY(updated.wait());
    auto *filter = window.findChild<QLineEdit *>(QStringLiteral("gitFilter"));
    auto *list = window.findChild<GitFileList *>();
    list->setExpanded(list->model()->index(1, 0), false);
    filter->setText(QStringLiteral("B.TXT"));
    QCOMPARE(shown(window), QStringList{QStringLiteral("src/b.txt")}); // a group without files goes as well
    QCOMPARE(list->model()->rowCount(), 1);
    QVERIFY(list->isExpanded(list->model()->index(0, 0)));
    filter->setText(QStringLiteral("[x")); // not a pattern
    QCOMPARE(list->model()->rowCount(), 0);
    filter->clear();
    QCOMPARE(shown(window).size(), 4);
    QVERIFY(list->isExpanded(list->model()->index(0, 0)));
    QVERIFY(!list->isExpanded(list->model()->index(1, 0))); // still closed
}

void WorkingTreeWindowTest::testFollowsTheRepository()
{
    WorkingTreeWindow window(m_repo->root(), {}, nullptr);
    QSignalSpy updated(&window, &WorkingTreeWindow::updated);
    QVERIFY(updated.wait());
    m_repo->commitAll("second");
    QTRY_COMPARE_WITH_TIMEOUT(shown(window), QStringList(), 10000);
    m_repo->write(QStringLiteral("a.txt"), "again\n");
    GitOperations::instance()->notifyChanged(m_repo->root(), QString());
    QTRY_COMPARE(shown(window), QStringList{QStringLiteral("a.txt")});
}

void WorkingTreeWindowTest::testIgnoredFiles()
{
    GitFileList list(GitFileList::Form::Full, QStringLiteral("test"));
    list.setCommitOffered(true);
    const GitRepository repository(m_repo->root());
    list.setFiles(m_repo->root(), repository.changes(GitRepository::NewFolders::AsWhole, GitRepository::Ignored::Included).sortedEntries());
    // Nothing to compare, add or commit.
    for (const QStringList &paths : {QStringList{QStringLiteral("debug.log")}, QStringList{QStringLiteral("debug.log"), QStringLiteral("a.txt")}}) {
        list.setSelectedPaths(paths);
        QMenu menu;
        list.fillContextMenu(&menu);
        QVERIFY(!menu.isEmpty());
        for (const char *name : {"compare", "unifiedDiff", "commit", "gitAdd"}) {
            QVERIFY2(!menu.findChild<QAction *>(QLatin1String(name)), name);
        }
    }
}

void WorkingTreeWindowTest::testOneWindowPerRepository()
{
    const QPointer<WorkingTreeWindow> first = WorkingTreeWindow::open(m_repo->root(), {}, nullptr);
    QCOMPARE(WorkingTreeWindow::open(m_repo->root(), {QStringLiteral("src/")}, nullptr), first.data());
    QVERIFY(!first->findChild<QCheckBox *>(QStringLiteral("gitWholeProject"))->isChecked());
    const TestRepository other;
    const QPointer<WorkingTreeWindow> second = WorkingTreeWindow::open(other.root(), {}, nullptr);
    QVERIFY(second != first);
    first->close();
    second->close();
    QTRY_VERIFY(!first && !second);
}

void WorkingTreeWindowTest::testLabelsOfCommits()
{
    using Ref = GitRepository::Ref;
    m_repo->git("branch feature/x");
    m_repo->git("tag v1");
    m_repo->git("update-ref refs/remotes/origin/main HEAD");
    m_repo->git("symbolic-ref refs/remotes/origin/HEAD refs/remotes/origin/main");
    const auto refs = [this]() {
        QStringList result;
        const QList<Ref> list = GitRepository(m_repo->root()).log(1).constFirst().refs;
        for (const Ref &ref : list) {
            result.append(QStringLiteral("%1:%2").arg(int(ref.kind)).arg(ref.name));
        }
        result.sort();
        return result.join(QLatin1Char(' '));
    };
    QCOMPARE(refs(), QStringLiteral("0:main 1:feature/x 2:origin/main 3:v1"));
    m_repo->git("switch -q --detach");
    QCOMPARE(refs(), QStringLiteral("0:HEAD 1:feature/x 1:main 2:origin/main 3:v1"));

    CommitList list;
    list.setCommits(GitRepository(m_repo->root()).log(5));
    QCOMPARE(list.topLevelItemCount(), 1);
    QCOMPARE(list.topLevelItem(0)->text(0), QStringLiteral("start"));
    QVERIFY(!list.grab().isNull()); // paints the labels
}

void WorkingTreeWindowTest::testAge()
{
    const QDateTime now(QDate(2026, 12, 18), QTime(12, 0));
    QCOMPARE(CommitList::age(now.addSecs(-30), now), QStringLiteral("0 min"));
    QCOMPARE(CommitList::age(now.addSecs(60), now), QStringLiteral("0 min")); // a clock that is ahead
    QCOMPARE(CommitList::age(now.addSecs(-59 * 60), now), QStringLiteral("59 min"));
    QCOMPARE(CommitList::age(now.addSecs(-23 * 3600), now), QStringLiteral("23 h"));
    QCOMPARE(CommitList::age(now.addDays(-1), now), QStringLiteral("1 day"));
    QCOMPARE(CommitList::age(now.addDays(-30), now), QStringLiteral("30 days"));
    QVERIFY(CommitList::age(now.addDays(-31), now).contains(QLatin1String("26")));
}

QTEST_MAIN(WorkingTreeWindowTest)

#include "workingtreewindowtest.moc"
