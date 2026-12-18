/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "commitdialog.h"
#include "gitoperations.h"
#include "testrepository.h"

#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

class CommitDialogTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void testDefaultWithoutStagedFiles();
    void testDefaultWithStagedFiles();
    void testOtherStagedFilesStayStaged();
    void testStagedPartOnly();
    void testStagedPartWithAnotherWholeFile();
    void testStagedPartNeedsAllStagedFiles();
    void testWholeOfAPartlyStagedFile();
    void testAddedFile();
    void testStoppedTracking();
    void testRename();
    void testDeletedFile();
    void testNamesWithPatterns();
    void testFirstCommit();
    void testMessageWithHash();
    void testAmend();
    void testAmendMessageOnly();
    void testFailingHook();
    void testMerge();
    void testRebaseIsRefused();
    void testDiff();
    void testOpenedForSomeFiles();
    void testFilesAddedMeanwhile();

private:
    /// Commits; @return the error or an empty string.
    QString commit(CommitDialog *dialog);
    QString lastFiles() const;

    std::unique_ptr<TestRepository> m_repo;
};

void CommitDialogTest::initTestCase()
{
    isolateGit();
    QStandardPaths::setTestModeEnabled(true);
}

void CommitDialogTest::init()
{
    m_repo = std::make_unique<TestRepository>();
    m_repo->write(QStringLiteral("a.txt"), "1\n2\n3\n4\n5\n6\n7\n8\n9\n");
    m_repo->write(QStringLiteral("b.txt"), "b\n");
    m_repo->write(QStringLiteral("c.txt"), "c\n");
    m_repo->commitAll("start");
}

QString CommitDialogTest::commit(CommitDialog *dialog)
{
    if (!dialog->canCommit()) {
        return QStringLiteral("not possible: ") + dialog->problem();
    }
    dialog->accept();
    const bool ended = QTest::qWaitFor(
        [dialog]() {
            return dialog->result() == QDialog::Accepted || !dialog->problem().isEmpty();
        },
        20000);
    return ended ? dialog->problem() : QStringLiteral("timeout");
}

QString CommitDialogTest::lastFiles() const
{
    return m_repo->git("show --format= --name-status --no-renames HEAD")
        .replace(QLatin1Char('\t'), QLatin1Char(' '))
        .replace(QLatin1Char('\n'), QLatin1Char(','));
}

void CommitDialogTest::testDefaultWithoutStagedFiles()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("new/x.txt"), "x\n");
    m_repo->write(QStringLiteral("new/y.txt"), "y\n");
    CommitDialog dialog(m_repo->root());
    QCOMPARE(dialog.checkedPaths(), QStringList{QStringLiteral("a.txt")});
    QVERIFY(!dialog.canCommit()); // no message
    dialog.setMessage(QStringLiteral("Change"));
    // New files can be chosen one by one.
    dialog.setCheckState(QStringLiteral("new/x.txt"), Qt::Checked);
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(lastFiles(), QStringLiteral("M a.txt,A new/x.txt"));
    QCOMPARE(m_repo->status(), QStringLiteral("?? new/y.txt\n"));
}

void CommitDialogTest::testDefaultWithStagedFiles()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    m_repo->git("add b.txt");
    CommitDialog dialog(m_repo->root());
    QCOMPARE(dialog.checkedPaths(), QStringList({QStringLiteral("a.txt"), QStringLiteral("b.txt")}));
}

void CommitDialogTest::testOtherStagedFilesStayStaged()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    m_repo->git("add b.txt");
    CommitDialog dialog(m_repo->root());
    dialog.setCheckState(QStringLiteral("a.txt"), Qt::Checked);
    dialog.setCheckState(QStringLiteral("b.txt"), Qt::Unchecked);
    dialog.setMessage(QStringLiteral("Only a"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(lastFiles(), QStringLiteral("M a.txt"));
    QCOMPARE(m_repo->status(), QStringLiteral("M  b.txt\n"));
}

void CommitDialogTest::testStagedPartOnly()
{
    m_repo->write(QStringLiteral("a.txt"), "staged\n2\n3\n4\n5\n6\n7\n8\n9\n");
    m_repo->git("add a.txt");
    const QByteArray later = "staged\n2\n3\n4\n5\n6\n7\n8\nlater\n";
    m_repo->write(QStringLiteral("a.txt"), later);
    CommitDialog dialog(m_repo->root());
    QCOMPARE(dialog.checkState(QStringLiteral("a.txt")), Qt::PartiallyChecked);
    dialog.setMessage(QStringLiteral("Staged part"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(m_repo->git("show HEAD:a.txt"), QStringLiteral("staged\n2\n3\n4\n5\n6\n7\n8\n9"));
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), later);
    QCOMPARE(m_repo->status(), QStringLiteral(" M a.txt\n"));
}

void CommitDialogTest::testStagedPartWithAnotherWholeFile()
{
    m_repo->write(QStringLiteral("a.txt"), "staged\n");
    m_repo->git("add a.txt");
    m_repo->write(QStringLiteral("a.txt"), "later\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    CommitDialog dialog(m_repo->root());
    dialog.setCheckState(QStringLiteral("b.txt"), Qt::Checked);
    dialog.setCheckState(QStringLiteral("new.txt"), Qt::Checked);
    dialog.setMessage(QStringLiteral("Mixed"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(lastFiles(), QStringLiteral("M a.txt,M b.txt,A new.txt"));
    QCOMPARE(m_repo->git("show HEAD:a.txt"), QStringLiteral("staged"));
    QCOMPARE(m_repo->status(), QStringLiteral(" M a.txt\n"));
}

void CommitDialogTest::testStagedPartNeedsAllStagedFiles()
{
    m_repo->write(QStringLiteral("a.txt"), "staged\n");
    m_repo->write(QStringLiteral("b.txt"), "staged\n");
    m_repo->git("add a.txt b.txt");
    m_repo->write(QStringLiteral("a.txt"), "later\n");
    CommitDialog dialog(m_repo->root());
    dialog.setMessage(QStringLiteral("Message"));
    QVERIFY(dialog.canCommit());
    dialog.setCheckState(QStringLiteral("b.txt"), Qt::Unchecked);
    QVERIFY(!dialog.canCommit());
    QVERIFY(!dialog.problem().isEmpty());
}

void CommitDialogTest::testWholeOfAPartlyStagedFile()
{
    m_repo->write(QStringLiteral("a.txt"), "staged\n");
    m_repo->git("add a.txt");
    m_repo->write(QStringLiteral("a.txt"), "later\n");
    CommitDialog dialog(m_repo->root());
    dialog.setCheckState(QStringLiteral("a.txt"), Qt::Checked);
    dialog.setMessage(QStringLiteral("All of it"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(m_repo->git("show HEAD:a.txt"), QStringLiteral("later"));
    QCOMPARE(m_repo->status(), QString());
}

void CommitDialogTest::testAddedFile()
{
    // Changed again since it was added: still a whole file.
    m_repo->write(QStringLiteral("0.txt"), "first\n");
    m_repo->git("add 0.txt");
    m_repo->write(QStringLiteral("0.txt"), "second\n");
    CommitDialog dialog(m_repo->root());
    QCOMPARE(dialog.checkState(QStringLiteral("0.txt")), Qt::Checked);
    dialog.setMessage(QStringLiteral("Add"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(m_repo->git("show HEAD:0.txt"), QStringLiteral("second"));
    QCOMPARE(m_repo->status(), QString());
}

void CommitDialogTest::testStoppedTracking()
{
    // The usual way to ignore a file that was committed once: it stays on the disk.
    m_repo->write(QStringLiteral(".gitignore"), "a.txt\n");
    m_repo->git("rm -q --cached a.txt");
    CommitDialog dialog(m_repo->root());
    QCOMPARE(dialog.checkState(QStringLiteral("a.txt")), Qt::Checked);
    dialog.setCheckState(QStringLiteral(".gitignore"), Qt::Checked);
    dialog.setMessage(QStringLiteral("Stop tracking"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(lastFiles(), QStringLiteral("A .gitignore,D a.txt"));
    QVERIFY(QFile::exists(m_repo->path(QStringLiteral("a.txt"))));
    QCOMPARE(m_repo->status(), QString());
}

void CommitDialogTest::testRename()
{
    m_repo->git("mv a.txt renamed.txt");
    CommitDialog dialog(m_repo->root());
    QCOMPARE(dialog.checkedPaths(), QStringList{QStringLiteral("renamed.txt")});
    dialog.setMessage(QStringLiteral("Rename"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(lastFiles(), QStringLiteral("D a.txt,A renamed.txt"));
    QCOMPARE(m_repo->status(), QString());
}

void CommitDialogTest::testDeletedFile()
{
    QVERIFY(QFile::remove(m_repo->path(QStringLiteral("b.txt")))); // not staged
    m_repo->git("rm -q c.txt"); // staged
    CommitDialog dialog(m_repo->root());
    dialog.setCheckState(QStringLiteral("b.txt"), Qt::Checked);
    dialog.setMessage(QStringLiteral("Delete"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(lastFiles(), QStringLiteral("D b.txt,D c.txt"));
    QCOMPARE(m_repo->status(), QString());
}

void CommitDialogTest::testNamesWithPatterns()
{
    // For git a pathspec with '*' is a pattern, and one with a leading ':' has options.
    m_repo->write(QStringLiteral("*.txt"), "star\n");
    m_repo->write(QStringLiteral(":x ä.txt"), "colon\n");
    m_repo->write(QStringLiteral("other.txt"), "other\n");
    CommitDialog dialog(m_repo->root());
    dialog.setCheckState(QStringLiteral("*.txt"), Qt::Checked);
    dialog.setCheckState(QStringLiteral(":x ä.txt"), Qt::Checked);
    dialog.setMessage(QStringLiteral("Odd names"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(m_repo->git("show --format= --name-only -z HEAD").split(QChar(0), Qt::SkipEmptyParts),
             QStringList({QStringLiteral("*.txt"), QStringLiteral(":x ä.txt")}));
    QCOMPARE(m_repo->status(), QStringLiteral("?? other.txt\n"));
}

void CommitDialogTest::testFirstCommit()
{
    const TestRepository empty;
    empty.write(QStringLiteral("first.txt"), "first\n");
    CommitDialog dialog(empty.root());
    dialog.setCheckState(QStringLiteral("first.txt"), Qt::Checked);
    dialog.setMessage(QStringLiteral("First"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(empty.git("log --format=%s"), QStringLiteral("First"));
}

void CommitDialogTest::testMessageWithHash()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    CommitDialog dialog(m_repo->root());
    dialog.setMessage(QStringLiteral("#18: Fix it\n\n# not a comment"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(m_repo->git("log -1 --format=%B"), QStringLiteral("#18: Fix it\n\n# not a comment"));
}

void CommitDialogTest::testAmend()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    CommitDialog dialog(m_repo->root());
    dialog.setAmend(true);
    QCOMPARE(dialog.message(), QStringLiteral("start"));
    dialog.setAmend(false);
    QCOMPARE(dialog.message(), QString());
    dialog.setAmend(true);
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(m_repo->git("rev-list --count HEAD"), QStringLiteral("1"));
    QCOMPARE(m_repo->git("show HEAD:a.txt"), QStringLiteral("changed"));

    // A commit that is on a remote repository: a warning, not an obstacle.
    m_repo->git("update-ref refs/remotes/origin/main HEAD");
    CommitDialog published(m_repo->root());
    published.setAmend(true);
    QVERIFY(published.problem().contains(QLatin1String("already on a remote")));
    QVERIFY(published.canCommit());
}

void CommitDialogTest::testAmendMessageOnly()
{
    // Staged changes must not slip into the commit.
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->git("add a.txt");
    CommitDialog dialog(m_repo->root());
    dialog.setAmend(true);
    dialog.setCheckState(QStringLiteral("a.txt"), Qt::Unchecked);
    dialog.setMessage(QStringLiteral("Better"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(m_repo->git("log --format=%s"), QStringLiteral("Better"));
    QCOMPARE(m_repo->status(), QStringLiteral("M  a.txt\n"));
}

void CommitDialogTest::testFailingHook()
{
    m_repo->write(QStringLiteral(".git/hooks/pre-commit"), "#!/bin/sh\necho 'not like this' >&2\nexit 1\n");
    QFile::setPermissions(m_repo->path(QStringLiteral(".git/hooks/pre-commit")), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    CommitDialog dialog(m_repo->root());
    dialog.setCheckState(QStringLiteral("new.txt"), Qt::Checked);
    dialog.setMessage(QStringLiteral("Message"));
    QVERIFY(commit(&dialog).contains(QLatin1String("not like this")));
    QCOMPARE(dialog.result(), int(QDialog::Rejected));
    // Everything as before, and another attempt is possible.
    QCOMPARE(m_repo->status(), QStringLiteral("?? new.txt\n"));
    QCOMPARE(m_repo->read(QStringLiteral("new.txt")), QByteArray("new\n"));
    QCOMPARE(dialog.message(), QStringLiteral("Message"));
    QVERIFY(dialog.canCommit());
}

void CommitDialogTest::testMerge()
{
    m_repo->git("switch -q -c topic");
    m_repo->write(QStringLiteral("a.txt"), "topic\n");
    m_repo->write(QStringLiteral("topic.txt"), "topic\n");
    m_repo->commitAll("topic");
    m_repo->git("switch -q main");
    m_repo->write(QStringLiteral("a.txt"), "main\n");
    m_repo->commitAll("main");
    m_repo->git("merge topic", true);

    CommitDialog dialog(m_repo->root());
    QCOMPARE(dialog.message(), QStringLiteral("Merge branch 'topic'"));
    QVERIFY(!dialog.canCommit());
    dialog.setCheckState(QStringLiteral("a.txt"), Qt::Checked);
    QVERIFY(dialog.canCommit());
    QVERIFY(commit(&dialog).contains(QLatin1String("conflict markers")));
    QCOMPARE(m_repo->git("rev-list --count HEAD"), QStringLiteral("2"));

    m_repo->write(QStringLiteral("a.txt"), "both\n");
    dialog.accept();
    QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(m_repo->git("show HEAD:a.txt"), QStringLiteral("both"));
    QCOMPARE(m_repo->git("show HEAD:topic.txt"), QStringLiteral("topic"));
    QCOMPARE(m_repo->git("rev-list --parents -1 HEAD").split(QLatin1Char(' ')).size(), 3); // a merge
    QCOMPARE(m_repo->status(), QString());
}

void CommitDialogTest::testRebaseIsRefused()
{
    m_repo->git("switch -q -c topic");
    m_repo->write(QStringLiteral("a.txt"), "topic\n");
    m_repo->commitAll("topic");
    m_repo->git("switch -q main");
    m_repo->write(QStringLiteral("a.txt"), "main\n");
    m_repo->commitAll("main");
    m_repo->git("switch -q topic");
    m_repo->git("rebase -q main", true);
    CommitDialog dialog(m_repo->root());
    dialog.setCheckState(QStringLiteral("a.txt"), Qt::Checked);
    dialog.setMessage(QStringLiteral("Message"));
    QVERIFY(!dialog.canCommit());
    QVERIFY(dialog.problem().contains(QLatin1String("rebase")));
}

void CommitDialogTest::testDiff()
{
    m_repo->write(QStringLiteral("a.txt"), "staged\n2\n3\n4\n5\n6\n7\n8\n9\n");
    m_repo->git("add a.txt");
    m_repo->write(QStringLiteral("a.txt"), "staged\n2\n3\n4\n5\n6\n7\n8\nlater\n");
    m_repo->write(QStringLiteral("new.txt"), "brand new\n");
    m_repo->write(QStringLiteral("Müller.txt"), "umlaut\n");
    CommitDialog dialog(m_repo->root());
    // The staged part, then the whole file.
    QTRY_VERIFY(dialog.diffText().contains(QLatin1String("+staged")));
    QVERIFY(!dialog.diffText().contains(QLatin1String("+later")));
    dialog.setCheckState(QStringLiteral("a.txt"), Qt::Checked);
    QTRY_VERIFY(dialog.diffText().contains(QLatin1String("+later")));
    QVERIFY(dialog.diffText().contains(QLatin1String("+staged")));
    dialog.setCheckState(QStringLiteral("new.txt"), Qt::Checked);
    QTRY_VERIFY(dialog.diffText().contains(QLatin1String("+brand new")));
    dialog.setCheckState(QStringLiteral("Müller.txt"), Qt::Checked);
    QTRY_VERIFY(dialog.diffText().contains(QStringLiteral("b/Müller.txt")));
}

void CommitDialogTest::testOpenedForSomeFiles()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    m_repo->write(QStringLiteral("sub/x.txt"), "x\n");
    m_repo->write(QStringLiteral("sub2/y.txt"), "y\n");
    m_repo->git("add sub2");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    // All are listed, but only the chosen ones are checked; a new file only if it was named itself.
    const CommitDialog files(m_repo->root(), nullptr, {QStringLiteral("b.txt"), QStringLiteral("new.txt")});
    QCOMPARE(files.checkedPaths(), QStringList({QStringLiteral("b.txt"), QStringLiteral("new.txt")}));
    const CommitDialog folder(m_repo->root(), nullptr, {QStringLiteral("sub/")});
    QCOMPARE(folder.checkedPaths(), QStringList());
    const CommitDialog folder2(m_repo->root(), nullptr, {QStringLiteral("sub2/")});
    QCOMPARE(folder2.checkedPaths(), QStringList{QStringLiteral("sub2/y.txt")});
}

void CommitDialogTest::testFilesAddedMeanwhile()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    CommitDialog dialog(m_repo->root());
    dialog.setMessage(QStringLiteral("Message"));
    dialog.setCheckState(QStringLiteral("a.txt"), Qt::Unchecked);
    QCOMPARE(dialog.checkedPaths(), QStringList{QStringLiteral("b.txt")});
    // With the context menu of the list.
    m_repo->git("add new.txt");
    GitOperations::instance()->notifyChanged(m_repo->root(), QString());
    QCOMPARE(dialog.checkedPaths(), QStringList({QStringLiteral("b.txt"), QStringLiteral("new.txt")}));
    QCOMPARE(dialog.message(), QStringLiteral("Message"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(lastFiles(), QStringLiteral("M b.txt,A new.txt"));
}

QTEST_MAIN(CommitDialogTest)

#include "commitdialogtest.moc"
