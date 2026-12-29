/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "commitdialog.h"
#include "commitdraft.h"
#include "commitwidgets.h"
#include "gitoperations.h"
#include "gitrepository.h"
#include "testrepository.h"

#include <QDateTime>
#include <QFile>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPointer>
#include <QSignalSpy>
#include <QSortFilterProxyModel>
#include <QStyle>
#include <QTest>
#include <QToolButton>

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
    void testStagedPartComesBack();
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
    void testBinaryDiff();
    void testOpenedForSomeFiles();
    void testFilesAddedMeanwhile();
    void testSharedState();
    void testMessageIsKept();
    void testNewChanges();
    void testRecentMessages();
    void testStay();
    void testCheckLinks();
    void testControlEnter();
    void testOneWindowPerRepository();

private:
    /// Commits; @return the error or an empty string.
    QString commit(CommitDialog *dialog);
    QString lastFiles() const;

    std::unique_ptr<TestRepository> m_repo;
};

void CommitDialogTest::initTestCase()
{
    isolateGit();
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
    if (!dialog->draft()->canCommit()) {
        return QStringLiteral("not possible: ") + dialog->draft()->problem();
    }
    dialog->accept();
    const bool ended = QTest::qWaitFor(
        [dialog]() {
            return dialog->result() == QDialog::Accepted || (!dialog->draft()->isCommitting() && !dialog->draft()->problem().isEmpty());
        },
        20000);
    return ended ? dialog->draft()->problem() : QStringLiteral("timeout");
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
    QCOMPARE(dialog.draft()->checkedPaths(), QStringList{QStringLiteral("a.txt")});
    QVERIFY(!dialog.draft()->canCommit()); // no message
    dialog.draft()->setMessage(QStringLiteral("Change"));
    // New files can be chosen one by one.
    dialog.draft()->setCheckState(QStringLiteral("new/x.txt"), Qt::Checked);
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
    QCOMPARE(dialog.draft()->checkedPaths(), QStringList({QStringLiteral("a.txt"), QStringLiteral("b.txt")}));
}

void CommitDialogTest::testOtherStagedFilesStayStaged()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    m_repo->git("add b.txt");
    CommitDialog dialog(m_repo->root());
    dialog.draft()->setCheckState(QStringLiteral("a.txt"), Qt::Checked);
    dialog.draft()->setCheckState(QStringLiteral("b.txt"), Qt::Unchecked);
    dialog.draft()->setMessage(QStringLiteral("Only a"));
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
    QCOMPARE(dialog.draft()->checkState(QStringLiteral("a.txt")), Qt::PartiallyChecked);
    dialog.draft()->setMessage(QStringLiteral("Staged part"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(m_repo->git("show HEAD:a.txt"), QStringLiteral("staged\n2\n3\n4\n5\n6\n7\n8\n9"));
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), later);
    QCOMPARE(m_repo->status(), QStringLiteral(" M a.txt\n"));
}

void CommitDialogTest::testStagedPartComesBack()
{
    // Partially checked is not lost after a click: it is the third state of a partly staged file.
    m_repo->write(QStringLiteral("a.txt"), "staged\n");
    m_repo->git("add a.txt");
    m_repo->write(QStringLiteral("a.txt"), "later\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    CommitDialog dialog(m_repo->root());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    auto *list = dialog.findChild<GitFileList *>(QStringLiteral("gitCommitFiles"));
    const QString a = QStringLiteral("a.txt");
    const QString b = QStringLiteral("b.txt");
    const auto clickBox = [list](const QString &path) {
        const QModelIndex index = qobject_cast<QSortFilterProxyModel *>(list->model())->mapFromSource(list->files()->indexOf(path));
        QStyleOptionViewItem option;
        option.initFrom(list);
        option.rect = list->visualRect(index);
        option.features |= QStyleOptionViewItem::HasCheckIndicator;
        const QRect box = list->style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &option, list);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, box.center());
    };
    QCOMPARE(dialog.draft()->checkState(a), Qt::PartiallyChecked);
    const Qt::CheckState cycle[] = {Qt::Checked, Qt::Unchecked, Qt::PartiallyChecked, Qt::Checked};
    for (const Qt::CheckState state : cycle) {
        clickBox(a);
        QCOMPARE(dialog.draft()->checkState(a), state);
    }
    // With the keyboard as well.
    list->setCurrentPath(a);
    const Qt::CheckState keys[] = {Qt::Unchecked, Qt::PartiallyChecked};
    for (const Qt::CheckState state : keys) {
        QTest::keyClick(list, Qt::Key_Space);
        QCOMPARE(dialog.draft()->checkState(a), state);
    }
    // A file that is not partly staged has two states.
    QCOMPARE(dialog.draft()->checkState(b), Qt::Checked);
    clickBox(b);
    QCOMPARE(dialog.draft()->checkState(b), Qt::Unchecked);
    clickBox(b);
    QCOMPARE(dialog.draft()->checkState(b), Qt::Checked);
}

void CommitDialogTest::testStagedPartWithAnotherWholeFile()
{
    m_repo->write(QStringLiteral("a.txt"), "staged\n");
    m_repo->git("add a.txt");
    m_repo->write(QStringLiteral("a.txt"), "later\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    CommitDialog dialog(m_repo->root());
    dialog.draft()->setCheckState(QStringLiteral("b.txt"), Qt::Checked);
    dialog.draft()->setCheckState(QStringLiteral("new.txt"), Qt::Checked);
    dialog.draft()->setMessage(QStringLiteral("Mixed"));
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
    dialog.draft()->setMessage(QStringLiteral("Message"));
    QVERIFY(dialog.draft()->canCommit());
    dialog.draft()->setCheckState(QStringLiteral("b.txt"), Qt::Unchecked);
    QVERIFY(!dialog.draft()->canCommit());
    QVERIFY(!dialog.draft()->problem().isEmpty());
}

void CommitDialogTest::testWholeOfAPartlyStagedFile()
{
    m_repo->write(QStringLiteral("a.txt"), "staged\n");
    m_repo->git("add a.txt");
    m_repo->write(QStringLiteral("a.txt"), "later\n");
    CommitDialog dialog(m_repo->root());
    dialog.draft()->setCheckState(QStringLiteral("a.txt"), Qt::Checked);
    dialog.draft()->setMessage(QStringLiteral("All of it"));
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
    QCOMPARE(dialog.draft()->checkState(QStringLiteral("0.txt")), Qt::Checked);
    dialog.draft()->setMessage(QStringLiteral("Add"));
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
    QCOMPARE(dialog.draft()->checkState(QStringLiteral("a.txt")), Qt::Checked);
    dialog.draft()->setCheckState(QStringLiteral(".gitignore"), Qt::Checked);
    dialog.draft()->setMessage(QStringLiteral("Stop tracking"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(lastFiles(), QStringLiteral("A .gitignore,D a.txt"));
    QVERIFY(QFile::exists(m_repo->path(QStringLiteral("a.txt"))));
    QCOMPARE(m_repo->status(), QString());
}

void CommitDialogTest::testRename()
{
    m_repo->git("mv a.txt renamed.txt");
    CommitDialog dialog(m_repo->root());
    QCOMPARE(dialog.draft()->checkedPaths(), QStringList{QStringLiteral("renamed.txt")});
    dialog.draft()->setMessage(QStringLiteral("Rename"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(lastFiles(), QStringLiteral("D a.txt,A renamed.txt"));
    QCOMPARE(m_repo->status(), QString());
}

void CommitDialogTest::testDeletedFile()
{
    QVERIFY(QFile::remove(m_repo->path(QStringLiteral("b.txt")))); // not staged
    m_repo->git("rm -q c.txt"); // staged
    CommitDialog dialog(m_repo->root());
    dialog.draft()->setCheckState(QStringLiteral("b.txt"), Qt::Checked);
    dialog.draft()->setMessage(QStringLiteral("Delete"));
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
    dialog.draft()->setCheckState(QStringLiteral("*.txt"), Qt::Checked);
    dialog.draft()->setCheckState(QStringLiteral(":x ä.txt"), Qt::Checked);
    dialog.draft()->setMessage(QStringLiteral("Odd names"));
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
    dialog.draft()->setCheckState(QStringLiteral("first.txt"), Qt::Checked);
    dialog.draft()->setMessage(QStringLiteral("First"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(empty.git("log --format=%s"), QStringLiteral("First"));
}

void CommitDialogTest::testMessageWithHash()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    CommitDialog dialog(m_repo->root());
    dialog.draft()->setMessage(QStringLiteral("#18: Fix it\n\n# not a comment"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(m_repo->git("log -1 --format=%B"), QStringLiteral("#18: Fix it\n\n# not a comment"));
}

void CommitDialogTest::testAmend()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    CommitDialog dialog(m_repo->root());
    dialog.draft()->setAmend(true);
    QCOMPARE(dialog.draft()->message(), QStringLiteral("start"));
    dialog.draft()->setAmend(false);
    QCOMPARE(dialog.draft()->message(), QString());
    dialog.draft()->setAmend(true);
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(m_repo->git("rev-list --count HEAD"), QStringLiteral("1"));
    QCOMPARE(m_repo->git("show HEAD:a.txt"), QStringLiteral("changed"));

    // A commit that is on a remote repository: a warning, not an obstacle.
    m_repo->git("update-ref refs/remotes/origin/main HEAD");
    CommitDialog published(m_repo->root());
    published.draft()->setAmend(true);
    QVERIFY(published.draft()->problem().contains(QLatin1String("already on a remote")));
    QVERIFY(published.draft()->canCommit());
}

void CommitDialogTest::testAmendMessageOnly()
{
    // Staged changes must not slip into the commit.
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->git("add a.txt");
    CommitDialog dialog(m_repo->root());
    dialog.draft()->setAmend(true);
    dialog.draft()->setCheckState(QStringLiteral("a.txt"), Qt::Unchecked);
    dialog.draft()->setMessage(QStringLiteral("Better"));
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
    dialog.draft()->setCheckState(QStringLiteral("new.txt"), Qt::Checked);
    dialog.draft()->setMessage(QStringLiteral("Message"));
    QVERIFY(commit(&dialog).contains(QLatin1String("not like this")));
    QCOMPARE(dialog.result(), int(QDialog::Rejected));
    // Everything as before, and another attempt is possible.
    QCOMPARE(m_repo->status(), QStringLiteral("?? new.txt\n"));
    QCOMPARE(m_repo->read(QStringLiteral("new.txt")), QByteArray("new\n"));
    QCOMPARE(dialog.draft()->message(), QStringLiteral("Message"));
    QVERIFY(dialog.draft()->canCommit());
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
    QCOMPARE(dialog.draft()->message(), QStringLiteral("Merge branch 'topic'"));
    QVERIFY(!dialog.draft()->canCommit());
    dialog.draft()->setCheckState(QStringLiteral("a.txt"), Qt::Checked);
    QVERIFY(dialog.draft()->canCommit());
    QVERIFY(commit(&dialog).contains(QLatin1String("conflict markers")));
    QCOMPARE(m_repo->git("rev-list --count HEAD"), QStringLiteral("2"));

    // The message says how the conflict was resolved, and follows a change.
    const QString message = QStringLiteral("Merge branch 'topic'\n\nMerged with conflicts:\n- a.txt: Resolved ");
    m_repo->write(QStringLiteral("a.txt"), "topic\n");
    dialog.draft()->readNow();
    QCOMPARE(dialog.draft()->message(), message + QStringLiteral("using theirs"));
    m_repo->write(QStringLiteral("a.txt"), "both\n");
    dialog.draft()->readNow();
    QCOMPARE(dialog.draft()->message(), message + QStringLiteral("manually"));
    // But not over the user's own text.
    dialog.draft()->setMessage(QStringLiteral("Mine"));
    m_repo->write(QStringLiteral("a.txt"), "main\n");
    dialog.draft()->readNow();
    QCOMPARE(dialog.draft()->message(), QStringLiteral("Mine"));
    m_repo->write(QStringLiteral("a.txt"), "both\n");
    dialog.draft()->readNow();
    dialog.draft()->setMessage(message + QStringLiteral("manually"));
    dialog.accept();
    QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(m_repo->git("log -1 --format=%B"), message + QStringLiteral("manually"));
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
    dialog.draft()->setCheckState(QStringLiteral("a.txt"), Qt::Checked);
    dialog.draft()->setMessage(QStringLiteral("Message"));
    QVERIFY(!dialog.draft()->canCommit());
    QVERIFY(dialog.draft()->problem().contains(QLatin1String("rebase")));
}

void CommitDialogTest::testBinaryDiff()
{
    // Git only says "Binary files … differ"; the sizes say more.
    using DiffOf = GitRepository::DiffOf;
    const GitRepository repository(m_repo->root());
    const auto size = [](qint64 bytes) {
        return QLocale().formattedDataSize(bytes);
    };
    const auto diff = [&](DiffOf of = DiffOf::WorkingTree) {
        const QList<GitStatus::Entry> entries = repository.changes().sortedEntries();
        return entries.isEmpty() ? QString() : repository.diff(entries.constFirst(), of);
    };
    const QByteArray data(3000, '\0');
    m_repo->write(QStringLiteral("data.bin"), data);
    QCOMPARE(diff(), QStringLiteral("data.bin\nNew binary file, %1\n").arg(size(3000)));
    m_repo->git("add data.bin");
    QCOMPARE(diff(DiffOf::Staged), QStringLiteral("data.bin\nNew binary file, %1\n").arg(size(3000)));
    m_repo->commitAll("data");
    m_repo->write(QStringLiteral("data.bin"), data + data);
    QCOMPARE(diff(), QStringLiteral("data.bin\nBinary file, %1 → %2\n").arg(size(3000), size(6000)));
    QVERIFY(QFile::remove(m_repo->path(QStringLiteral("data.bin"))));
    QCOMPARE(diff(), QStringLiteral("data.bin\nDeleted binary file, %1\n").arg(size(3000)));
}

void CommitDialogTest::testDiff()
{
    m_repo->write(QStringLiteral("a.txt"), "staged\n2\n3\n4\n5\n6\n7\n8\n9\n");
    m_repo->git("add a.txt");
    m_repo->write(QStringLiteral("a.txt"), "staged\n2\n3\n4\n5\n6\n7\n8\nlater\n");
    m_repo->write(QStringLiteral("new.txt"), "brand new\n");
    m_repo->write(QStringLiteral("Müller.txt"), "umlaut\n");
    CommitDialog dialog(m_repo->root());
    dialog.show();
    dialog.setCurrentPath(QStringLiteral("a.txt"));
    // The staged part, then the whole file.
    QTRY_VERIFY(dialog.diffText().contains(QLatin1String("+staged")));
    QVERIFY(!dialog.diffText().contains(QLatin1String("+later")));
    dialog.draft()->setCheckState(QStringLiteral("a.txt"), Qt::Checked);
    QTRY_VERIFY(dialog.diffText().contains(QLatin1String("+later")));
    QVERIFY(dialog.diffText().contains(QLatin1String("+staged")));
    dialog.setCurrentPath(QStringLiteral("new.txt"));
    dialog.draft()->setCheckState(QStringLiteral("new.txt"), Qt::Checked);
    QTRY_VERIFY(dialog.diffText().contains(QLatin1String("+brand new")));
    dialog.setCurrentPath(QStringLiteral("Müller.txt"));
    dialog.draft()->setCheckState(QStringLiteral("Müller.txt"), Qt::Checked);
    QTRY_VERIFY(dialog.diffText().contains(QStringLiteral("b/Müller.txt")));
    if (const QString file = qEnvironmentVariable("ORCINUS_GIT_PANEL_SCREENSHOT"); !file.isEmpty()) {
        dialog.draft()->setMessage(QStringLiteral("Make the player jump higher\n\nThe first level needs it."));
        QVERIFY(dialog.grab().save(file + QStringLiteral("-window.png")));
    }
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
    QCOMPARE(files.draft()->checkedPaths(), QStringList({QStringLiteral("b.txt"), QStringLiteral("new.txt")}));
    const CommitDialog folder(m_repo->root(), nullptr, {QStringLiteral("sub/")});
    QCOMPARE(folder.draft()->checkedPaths(), QStringList());
    const CommitDialog folder2(m_repo->root(), nullptr, {QStringLiteral("sub2/")});
    QCOMPARE(folder2.draft()->checkedPaths(), QStringList{QStringLiteral("sub2/y.txt")});
}

void CommitDialogTest::testFilesAddedMeanwhile()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    CommitDialog dialog(m_repo->root());
    dialog.draft()->setMessage(QStringLiteral("Message"));
    dialog.draft()->setCheckState(QStringLiteral("a.txt"), Qt::Unchecked);
    QCOMPARE(dialog.draft()->checkedPaths(), QStringList{QStringLiteral("b.txt")});
    // With the context menu of the list.
    m_repo->git("add new.txt");
    GitOperations::instance()->notifyChanged(m_repo->root(), QString());
    QTRY_COMPARE(dialog.draft()->checkedPaths(), QStringList({QStringLiteral("b.txt"), QStringLiteral("new.txt")}));
    QCOMPARE(dialog.draft()->message(), QStringLiteral("Message"));
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(lastFiles(), QStringLiteral("M b.txt,A new.txt"));
}

void CommitDialogTest::testSharedState()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    CommitDialog first(m_repo->root());
    auto *list = first.findChild<CommitFileList *>();
    auto *message = first.findChild<QPlainTextEdit *>(QStringLiteral("gitCommitMessage"));
    message->setPlainText(QStringLiteral("From the first"));
    list->files()->setData(list->files()->indexOf(QStringLiteral("a.txt")), Qt::Unchecked, Qt::CheckStateRole);
    QCOMPARE(first.draft()->checkedPaths(), QStringList{QStringLiteral("b.txt")});

    // Another place for the same repository: the same state, in both directions.
    CommitDialog second(m_repo->root());
    QCOMPARE(second.draft(), first.draft());
    QCOMPARE(second.findChild<QPlainTextEdit *>(QStringLiteral("gitCommitMessage"))->toPlainText(), QStringLiteral("From the first"));
    QCOMPARE(second.findChild<CommitFileList *>()->files()->checkState(QStringLiteral("a.txt")), Qt::Unchecked);
    second.draft()->setCheckState(QStringLiteral("a.txt"), Qt::Checked);
    QCOMPARE(list->files()->checkState(QStringLiteral("a.txt")), Qt::Checked);
    second.draft()->setCheckState(QStringLiteral("b.txt"), Qt::Unchecked);

    // What the user left out stays left out, also after the commit and when git has news.
    QCOMPARE(commit(&second), QString());
    QCOMPARE(first.result(), int(QDialog::Rejected)); // only the window that started it closes
    QCOMPARE(message->toPlainText(), QString());
    QTRY_COMPARE(first.draft()->entries().size(), 1);
    QCOMPARE(first.draft()->checkState(QStringLiteral("b.txt")), Qt::Unchecked);
    QVERIFY(first.draft()->summary().contains(QLatin1String("Committed 1 file")));
    QVERIFY(!first.findChild<QLabel *>(QStringLiteral("gitCommitDone"))->isHidden());
    first.draft()->setMessage(QStringLiteral("Next"));
    QVERIFY(first.findChild<QLabel *>(QStringLiteral("gitCommitDone"))->isHidden());
}

void CommitDialogTest::testMessageIsKept()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    {
        CommitDialog dialog(m_repo->root());
        dialog.draft()->setMessage(QStringLiteral("Begun\n\nwith two parts"));
        dialog.draft()->setAmend(true); // does not replace a message
        QCOMPARE(dialog.draft()->message(), QStringLiteral("Begun\n\nwith two parts"));
    }
    CommitDraft *draft = CommitDraft::of(m_repo->root());
    QTest::qWait(1200); // it is saved a moment later
    delete draft; // as when the program ends and starts again
    QCOMPARE(CommitDraft::of(m_repo->root())->message(), QStringLiteral("Begun\n\nwith two parts"));
    CommitDialog again(m_repo->root());
    QCOMPARE(commit(&again), QString());
    delete CommitDraft::of(m_repo->root());
    QCOMPARE(CommitDraft::of(m_repo->root())->message(), QString());
}

void CommitDialogTest::testNewChanges()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    CommitDialog dialog(m_repo->root());
    const auto *news = dialog.findChild<QLabel *>(QStringLiteral("gitCommitNews"));
    const auto change = [this](const QString &name) {
        m_repo->write(name, "changed\n");
        GitOperations::instance()->notifyChanged(m_repo->root(), QString());
    };
    // Nothing is being written: no note.
    change(QStringLiteral("b.txt"));
    QTRY_COMPARE(dialog.draft()->checkedPaths().size(), 2);
    QVERIFY(news->isHidden());

    dialog.draft()->setMessage(QStringLiteral("Message"));
    change(QStringLiteral("c.txt"));
    QTRY_COMPARE(dialog.draft()->checkedPaths().size(), 3); // checked as well, but it is said
    QCOMPARE(dialog.draft()->newChanges(), QStringList{QStringLiteral("c.txt")});
    QVERIFY(!news->isHidden());
    QVERIFY(news->text().contains(QLatin1Char('1')));
    // Untracked files are not checked, so there is nothing to say.
    change(QStringLiteral("new.txt"));
    QTRY_COMPARE(dialog.draft()->entries().size(), 4);
    QCOMPARE(dialog.draft()->newChanges(), QStringList{QStringLiteral("c.txt")});
    Q_EMIT const_cast<QLabel *>(news)->linkActivated(QString());
    QCOMPARE(dialog.draft()->checkedPaths(), QStringList({QStringLiteral("a.txt"), QStringLiteral("b.txt")}));
    QVERIFY(news->isHidden());
}

void CommitDialogTest::testRecentMessages()
{
    for (const QString &text : {QStringLiteral("One"), QStringLiteral("Two & more\n\nText"), QStringLiteral("One")}) {
        m_repo->write(QStringLiteral("a.txt"), QByteArray::number(QDateTime::currentMSecsSinceEpoch()) + text.toUtf8());
        CommitDialog dialog(m_repo->root());
        dialog.draft()->setMessage(text);
        QCOMPARE(commit(&dialog), QString());
    }
    CommitDialog dialog(m_repo->root());
    QCOMPARE(dialog.draft()->recentMessages(), QStringList({QStringLiteral("One"), QStringLiteral("Two & more\n\nText")}));
    QMenu *menu = dialog.findChild<QToolButton *>(QStringLiteral("gitCommitRecent"))->menu();
    Q_EMIT menu->aboutToShow();
    QCOMPARE(menu->actions().size(), 2);
    menu->actions().at(1)->trigger();
    QCOMPARE(dialog.draft()->message(), QStringLiteral("Two & more\n\nText"));
    // Of this repository only.
    const TestRepository other;
    QCOMPARE(CommitDraft::of(other.root())->recentMessages(), QStringList());
}

void CommitDialogTest::testStay()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    CommitDialog dialog(m_repo->root());
    dialog.show();
    dialog.draft()->setMessage(QStringLiteral("Message"));
    const QList<QAction *> actions = dialog.findChild<QToolButton *>(QStringLiteral("gitCommitButton"))->menu()->actions();
    QCOMPARE(actions.size(), 3);
    actions.at(1)->trigger();
    QTRY_VERIFY(!dialog.draft()->summary().isEmpty());
    QVERIFY(dialog.isVisible());
    QCOMPARE(m_repo->git("log -1 --format=%s"), QStringLiteral("Message"));
    QTRY_VERIFY(dialog.draft()->entries().isEmpty());
    QVERIFY(!dialog.draft()->canCommit());
}

void CommitDialogTest::testCheckLinks()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    QVERIFY(QFile::remove(m_repo->path(QStringLiteral("b.txt"))));
    m_repo->write(QStringLiteral("added.txt"), "added\n");
    m_repo->git("add added.txt");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    CommitDialog dialog(m_repo->root());
    auto *links = dialog.findChild<QLabel *>(QStringLiteral("gitCommitCheck"));
    const auto checked = [&dialog, links](const char *kind) {
        Q_EMIT links->linkActivated(QLatin1String(kind));
        return dialog.draft()->checkedPaths().join(QLatin1Char(' '));
    };
    QCOMPARE(checked("none"), QString());
    QCOMPARE(checked("all"), QStringLiteral("a.txt added.txt b.txt new.txt"));
    QCOMPARE(checked("versioned"), QStringLiteral("a.txt added.txt b.txt"));
    QCOMPARE(checked("new"), QStringLiteral("new.txt"));
    QCOMPARE(checked("added"), QStringLiteral("added.txt"));
    QCOMPARE(checked("deleted"), QStringLiteral("b.txt"));
    QCOMPARE(checked("modified"), QStringLiteral("a.txt"));
}

void CommitDialogTest::testControlEnter()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    CommitDialog dialog(m_repo->root());
    auto *message = dialog.findChild<QPlainTextEdit *>(QStringLiteral("gitCommitMessage"));
    QTest::keyClick(message, Qt::Key_Return, Qt::ControlModifier); // no message yet
    QVERIFY(!dialog.draft()->isCommitting());
    QTest::keyClicks(message, QStringLiteral("Typed"));
    QTest::keyClick(message, Qt::Key_Return, Qt::ControlModifier);
    QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(m_repo->git("log -1 --format=%s"), QStringLiteral("Typed"));
}

void CommitDialogTest::testOneWindowPerRepository()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    const QPointer<CommitDialog> first = CommitDialog::open(m_repo->root(), nullptr, {QStringLiteral("a.txt")});
    QVERIFY(!first->isModal());
    QCOMPARE(first->draft()->checkedPaths(), QStringList{QStringLiteral("a.txt")});
    QCOMPARE(CommitDialog::open(m_repo->root(), nullptr, {QStringLiteral("b.txt")}), first.data());
    QCOMPARE(first->draft()->checkedPaths(), QStringList{QStringLiteral("b.txt")});
    // For all: not what was chosen before.
    CommitDialog::open(m_repo->root(), nullptr);
    QCOMPARE(first->draft()->checkedPaths().size(), 2);
    // But what the user has changed stays.
    first->draft()->setCheckState(QStringLiteral("a.txt"), Qt::Unchecked);
    CommitDialog::open(m_repo->root(), nullptr);
    QCOMPARE(first->draft()->checkedPaths(), QStringList{QStringLiteral("b.txt")});
    first->close();
    QTRY_VERIFY(!first);
}

QTEST_MAIN(CommitDialogTest)

#include "commitdialogtest.moc"
