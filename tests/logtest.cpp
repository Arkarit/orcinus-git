/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "commitlist.h"
#include "gitjob.h"
#include "gitrepository.h"
#include "logwindow.h"
#include "testrepository.h"

#include <QLabel>
#include <QMenu>
#include <QProcess>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTest>
#include <QTreeWidget>

#include <algorithm>
#include <memory>

Q_DECLARE_METATYPE(GitRepository::Ref)

class LogTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void testCommitsAndLabels();
    void testDetails();
    void testDiff();
    void testDiffOfMergeAndBinary();
    void testPaths();
    void testFilter();
    void testReadsWhileScrolling();
    void testAllBranches();
    void testCommitMenu();
    void testRevertCommit();
    void testSaveFileAt();

private:
    static QStringList subjects(const LogWindow &window)
    {
        QStringList result;
        for (int i = 0; i < window.commits()->topLevelItemCount(); ++i) {
            result.append(window.commits()->topLevelItem(i)->text(0));
        }
        return result;
    }
    /// Waits until the window has read and shown commits.
    static bool shown(LogWindow *window)
    {
        if (window->isReading()) {
            QSignalSpy spy(window, &LogWindow::commitsShown);
            if (!spy.wait(10000)) {
                return false;
            }
        }
        return QTest::qWaitFor([window]() {
            return !window->isReading();
        });
    }

    std::unique_ptr<TestRepository> m_repo;
};

void LogTest::initTestCase()
{
    isolateGit();
}

void LogTest::init()
{
    m_repo = std::make_unique<TestRepository>();
    m_repo->write(QStringLiteral("a.txt"), "a\n");
    m_repo->commitAll("First");
    m_repo->write(QStringLiteral("b.txt"), "a text long enough to recognize the file when it is renamed\n");
    m_repo->commitAll("Second");
    m_repo->git("tag v1");
    m_repo->git("mv b.txt c.txt");
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->git("add -A");
    m_repo->git("commit -q -m Fix -m Body");
}

void LogTest::testCommitsAndLabels()
{
    LogWindow window(m_repo->root());
    QVERIFY(shown(&window));
    QCOMPARE(subjects(window), QStringList({QStringLiteral("Fix"), QStringLiteral("Second"), QStringLiteral("First")}));
    const auto refs = window.commits()->topLevelItem(0)->data(0, CommitList::RefsRole).value<QList<GitRepository::Ref>>();
    QCOMPARE(refs.size(), 1);
    QCOMPARE(refs.constFirst().name, QStringLiteral("main"));
    QCOMPARE(refs.constFirst().kind, GitRepository::Ref::Current);
    const auto tags = window.commits()->topLevelItem(1)->data(0, CommitList::RefsRole).value<QList<GitRepository::Ref>>();
    QCOMPARE(tags.constFirst().name, QStringLiteral("v1"));
    QCOMPARE(tags.constFirst().kind, GitRepository::Ref::Tag);
    QCOMPARE(window.findChild<QLabel *>(QStringLiteral("gitLogCount"))->text(), QStringLiteral("3 commits"));
}

void LogTest::testDetails()
{
    LogWindow window(m_repo->root());
    QVERIFY(shown(&window));
    QSignalSpy details(&window, &LogWindow::detailsShown);
    window.commits()->setCurrentItem(window.commits()->topLevelItem(0));
    QTRY_VERIFY(window.files()->topLevelItemCount() == 2);
    QVERIFY(window.message().startsWith(QLatin1String("Fix\n\nBody\n\nAuthor: Test <test@example.org>")));
    QCOMPARE(window.files()->topLevelItem(0)->text(0), QStringLiteral("a.txt"));
    QCOMPARE(window.files()->topLevelItem(0)->text(1), QStringLiteral("Modified"));
    QCOMPARE(window.files()->topLevelItem(1)->text(0), QStringLiteral("c.txt"));
    QCOMPARE(window.files()->topLevelItem(1)->text(1), QStringLiteral("Renamed"));
    // The first commit: its files are added.
    window.commits()->setCurrentItem(window.commits()->topLevelItem(2));
    QTRY_COMPARE(window.files()->topLevelItemCount(), 1);
    QTRY_COMPARE(window.files()->topLevelItem(0)->text(1), QStringLiteral("Added"));
}

void LogTest::testDiff()
{
    LogWindow window(m_repo->root());
    window.show(); // the diff is only read while it is visible
    QVERIFY(shown(&window));
    // The first file at once.
    QTRY_VERIFY(window.diffText().contains(QLatin1String("-a\n+changed\n")));
    window.files()->setCurrentItem(window.files()->topLevelItem(1));
    QTRY_VERIFY(window.diffText().contains(QLatin1String("rename from b.txt\nrename to c.txt")));
    QVERIFY(!window.diffText().contains(QLatin1String("changed")));
    // The first commit has no parent.
    window.commits()->setCurrentItem(window.commits()->topLevelItem(2));
    QTRY_VERIFY(window.diffText().contains(QLatin1String("--- /dev/null\n+++ b/a.txt")));

    // In the log of a file this one, not the first of the commit.
    LogWindow ofFile(m_repo->root(), {QStringLiteral("c.txt")});
    ofFile.show();
    QVERIFY(shown(&ofFile));
    QTRY_VERIFY(ofFile.diffText().contains(QLatin1String("rename to c.txt")));
    QCOMPARE(ofFile.files()->currentItem()->text(0), QStringLiteral("c.txt"));
}

void LogTest::testDiffOfMergeAndBinary()
{
    m_repo->git("switch -q -c side");
    m_repo->write(QStringLiteral("side.txt"), "side\n");
    m_repo->write(QStringLiteral("image.bin"), QByteArray("\0\1\2", 3));
    m_repo->write(QStringLiteral("model.psd"), "version https://git-lfs.github.com/spec/v1\noid sha256:0\nsize 5000\n");
    m_repo->commitAll("Side");
    m_repo->git("switch -q main");
    m_repo->write(QStringLiteral("main.txt"), "main\n");
    m_repo->commitAll("Main");
    m_repo->git("merge -q --no-ff -m Merged side");
    const GitRepository repository(m_repo->root());
    const QString merge = m_repo->git("rev-parse HEAD");
    const auto diff = [&](const QString &path) {
        const QList<GitStatus::Entry> files = repository.commitDetails(merge).files;
        const auto found = std::find_if(files.cbegin(), files.cend(), [&path](const GitStatus::Entry &entry) {
            return entry.path == path;
        });
        return found != files.cend() ? repository.diffOfCommit(merge, *found) : QString();
    };
    // Compared with the first parent only: main.txt is not a change of the merge.
    QCOMPARE(repository.commitDetails(merge).files.size(), 3);
    QVERIFY(diff(QStringLiteral("side.txt")).contains(QLatin1String("+side")));
    QVERIFY(diff(QStringLiteral("image.bin")).startsWith(QLatin1String("image.bin\nNew binary file, 3")));
    QVERIFY(diff(QStringLiteral("model.psd")).startsWith(QLatin1String("model.psd\nNew binary file in Git LFS, ")));
}

void LogTest::testPaths()
{
    LogWindow window(m_repo->root(), {QStringLiteral("a.txt")});
    QVERIFY(shown(&window));
    QCOMPARE(subjects(window), QStringList({QStringLiteral("Fix"), QStringLiteral("First")}));
    QVERIFY(window.windowTitle().endsWith(QLatin1String("Log of a.txt")));
}

void LogTest::testFilter()
{
    LogWindow window(m_repo->root());
    QVERIFY(shown(&window));
    window.setFilter(QStringLiteral("SEC"));
    QVERIFY(shown(&window));
    QCOMPARE(subjects(window), QStringList(QStringLiteral("Second")));
    QCOMPARE(window.findChild<QLabel *>(QStringLiteral("gitLogCount"))->text(), QStringLiteral("1 of 3 commits match"));
    window.setFilter(m_repo->git("rev-parse --short HEAD~2"));
    QCOMPARE(subjects(window), QStringList(QStringLiteral("First")));
    window.setFilter(QString());
    QCOMPARE(subjects(window).size(), 3);
}

void LogTest::testReadsWhileScrolling()
{
    QProcess many;
    many.setWorkingDirectory(m_repo->root());
    many.start(QStringLiteral("sh"), {QStringLiteral("-c"), QStringLiteral("for i in $(seq 1 520); do git commit -q --allow-empty -m c$i; done")});
    QVERIFY(many.waitForFinished(60000));
    LogWindow window(m_repo->root());
    window.resize(800, 400);
    window.show();
    QVERIFY(shown(&window));
    QCOMPARE(window.commits()->topLevelItemCount(), 500);
    QCOMPARE(window.findChild<QLabel *>(QStringLiteral("gitLogCount"))->text(), QStringLiteral("500 commits read, more while scrolling"));
    QScrollBar *bar = window.commits()->verticalScrollBar();
    bar->setValue(bar->maximum());
    QTRY_COMPARE(window.commits()->topLevelItemCount(), 523);
    QCOMPARE(window.findChild<QLabel *>(QStringLiteral("gitLogCount"))->text(), QStringLiteral("523 commits"));
    // A filter reads all of them.
    LogWindow filtered(m_repo->root());
    QVERIFY(shown(&filtered));
    filtered.setFilter(QStringLiteral("First"));
    QTRY_COMPARE(subjects(filtered), QStringList(QStringLiteral("First")));
}

void LogTest::testAllBranches()
{
    m_repo->git("switch -q -c other HEAD~1");
    m_repo->git("commit -q --allow-empty -m Other");
    m_repo->git("switch -q main");
    LogWindow window(m_repo->root());
    window.setAllBranches(false);
    QVERIFY(shown(&window));
    QVERIFY(!subjects(window).contains(QLatin1String("Other")));
    window.setAllBranches(true);
    QVERIFY(shown(&window));
    QTRY_VERIFY(subjects(window).contains(QLatin1String("Other")));
    window.setAllBranches(false);
}

void LogTest::testCommitMenu()
{
    m_repo->git("switch -q -c side HEAD~1");
    m_repo->git("commit -q --allow-empty -m Side");
    m_repo->git("switch -q main");
    m_repo->git("merge -q --no-ff -m MergedSide side");
    LogWindow window(m_repo->root());
    QVERIFY(shown(&window));
    const auto actions = [&window](int row) {
        QMenu menu;
        window.fillCommitMenu(&menu, window.commits()->topLevelItem(row));
        QStringList names;
        const QList<QAction *> all = menu.actions();
        for (const QAction *action : all) {
            if (!action->isSeparator()) {
                names.append(action->objectName() + (action->isEnabled() ? QString() : QStringLiteral("(off)")));
            }
        }
        return names.join(QLatin1Char(' '));
    };
    QCOMPARE(subjects(window).constFirst(), QStringLiteral("MergedSide"));
    QCOMPARE(actions(0), QStringLiteral("gitLogCopyHash gitLogCreateBranch gitLogCreateTag gitLogSwitch gitLogRevert(off)"));
    QCOMPARE(actions(1), QStringLiteral("gitLogCopyHash gitLogCreateBranch gitLogCreateTag gitLogSwitch gitLogRevert"));
}

void LogTest::testRevertCommit()
{
    GitJob job(GitJob::Operation::RevertCommit, m_repo->root(), {m_repo->git("rev-parse HEAD")});
    job.setAutoDelete(false);
    QSignalSpy finished(&job, &KJob::result);
    job.start();
    QVERIFY(finished.wait(20000));
    QCOMPARE(job.error(), 0);
    QVERIFY(m_repo->git("log -1 --format=%s").startsWith(QLatin1String("Revert \"Fix\"")));
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("a\n"));
    QVERIFY(job.successMessage().startsWith(QLatin1String("A new commit undoes the commit")));
}

void LogTest::testSaveFileAt()
{
    const QTemporaryDir target;
    const QString file = target.filePath(QStringLiteral("old.txt"));
    QCOMPARE(GitRepository(m_repo->root()).saveFileAt(m_repo->git("rev-parse HEAD~1"), QStringLiteral("a.txt"), file), QString());
    QFile saved(file);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), QByteArray("a\n"));
    QVERIFY(!GitRepository(m_repo->root()).saveFileAt(m_repo->git("rev-parse HEAD~1"), QStringLiteral("missing.txt"), file).isEmpty());
}

QTEST_MAIN(LogTest)

#include "logtest.moc"
