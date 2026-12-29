/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "giterrordialog.h"
#include "gitfilelist.h"
#include "gitjob.h"
#include "gitoperations.h"
#include "gitrepository.h"
#include "stashdialog.h"
#include "stashmenu.h"
#include "testrepository.h"

#include <QAbstractButton>
#include <QApplication>
#include <QFile>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>

#include <memory>

class StashTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void testStashAndPop();
    void testUntracked();
    void testNothingToStash();
    void testNamesAndBranches();
    void testOlderOneAfterNewerOnes();
    void testConflictKeepsIt();
    void testDrop();
    void testMenu();
    void testStashAndSwitch();
    void testChosenFiles();
    void testRenamedAndSpecialNames();
    void testFileWithoutChanges();
    void testDialogChecks();
    void testDialogStashes();

private:
    GitRepository repository() const
    {
        return GitRepository(m_repo->root());
    }
    /// Runs a job. @return Its error, empty on success. @param message Its success message.
    QString run(GitJob::Operation operation, const QStringList &arguments, QString *message = nullptr) const
    {
        GitJob job(operation, m_repo->root(), arguments);
        job.setAutoDelete(false);
        QSignalSpy finished(&job, &KJob::result);
        job.start();
        if (!finished.wait(20000)) {
            return QStringLiteral("timeout");
        }
        if (message) {
            *message = job.successMessage();
        }
        return job.error() ? job.errorText() : QString();
    }
    QString stashAll(const QString &name, bool untracked, QString *message = nullptr) const
    {
        QStringList arguments;
        if (untracked) {
            arguments.append(QStringLiteral("--include-untracked"));
        }
        if (!name.isEmpty()) {
            arguments += {QStringLiteral("--message"), name};
        }
        return run(GitJob::Operation::Stash, arguments, message);
    }
    QString pop(const QString &commit) const
    {
        return run(GitJob::Operation::PopStash, {commit});
    }

    /// Stashes these files with GitRepository::stash().
    QString stashFiles(const QStringList &paths, const QString &name = QString()) const
    {
        QList<GitStatus::Entry> chosen;
        const QList<GitStatus::Entry> entries = repository().changes(GitRepository::NewFolders::WithFiles).entries();
        for (const GitStatus::Entry &entry : entries) {
            if (paths.contains(entry.path)) {
                chosen.append(entry);
            }
        }
        return chosen.size() == paths.size() ? repository().stash(chosen, name) : QStringLiteral("no such change");
    }

    std::unique_ptr<TestRepository> m_repo;
};

void StashTest::initTestCase()
{
    isolateGit();
}

void StashTest::init()
{
    m_repo = std::make_unique<TestRepository>();
    m_repo->write(QStringLiteral("a.txt"), "a\n");
    m_repo->commitAll("First");
}

void StashTest::testStashAndPop()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    QCOMPARE(stashAll(QStringLiteral("Try it"), false), QString());
    QCOMPARE(m_repo->status(), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("a\n"));
    const QList<GitRepository::Stash> stashes = repository().stashes();
    QCOMPARE(stashes.size(), 1);
    QCOMPARE(pop(stashes.constFirst().commit), QString());
    QCOMPARE(m_repo->status(), QStringLiteral(" M a.txt\n"));
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("changed\n"));
    QVERIFY(repository().stashes().isEmpty());
}

void StashTest::testUntracked()
{
    m_repo->write(QStringLiteral(".gitignore"), "*.log\n");
    m_repo->commitAll("Ignore");
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    m_repo->write(QStringLiteral("debug.log"), "ignored\n");
    QCOMPARE(stashAll(QString(), false), QString());
    QCOMPARE(m_repo->status(), QStringLiteral("?? new.txt\n"));
    QCOMPARE(stashAll(QString(), true), QString());
    QCOMPARE(m_repo->status(), QString());
    QVERIFY(QFile::exists(m_repo->path(QStringLiteral("debug.log")))); // never the ignored ones
    QCOMPARE(pop(repository().stashes().constFirst().commit), QString());
    QCOMPARE(m_repo->status(), QStringLiteral("?? new.txt\n"));
}

void StashTest::testNothingToStash()
{
    QString message;
    QCOMPARE(stashAll(QString(), true, &message), QString());
    QVERIFY(message.endsWith(QLatin1String(" has no changes to stash.")));
    QVERIFY(repository().stashes().isEmpty());
}

void StashTest::testNamesAndBranches()
{
    m_repo->write(QStringLiteral("a.txt"), "1\n");
    QCOMPARE(stashAll(QString(), false), QString());
    m_repo->git("switch -q -c feature/x");
    m_repo->write(QStringLiteral("a.txt"), "2\n");
    QCOMPARE(stashAll(QStringLiteral("Named: with a colon"), false), QString());
    m_repo->git("switch -q --detach");
    m_repo->write(QStringLiteral("a.txt"), "3\n");
    QCOMPARE(stashAll(QString(), false), QString());
    const QList<GitRepository::Stash> stashes = repository().stashes();
    QCOMPARE(stashes.size(), 3);
    QCOMPARE(stashes.at(0).branch, QString());
    QCOMPARE(stashes.at(1).branch, QStringLiteral("feature/x"));
    QCOMPARE(stashes.at(1).message, QStringLiteral("Named: with a colon"));
    QCOMPARE(stashes.at(2).branch, QStringLiteral("main"));
    QCOMPARE(stashes.at(2).message, QString());
    QVERIFY(stashes.at(2).date.isValid());
}

void StashTest::testOlderOneAfterNewerOnes()
{
    // The commit identifies it, also when its number in git changes.
    m_repo->write(QStringLiteral("a.txt"), "old\n");
    QCOMPARE(stashAll(QStringLiteral("Old"), false), QString());
    const QString old = repository().stashes().constFirst().commit;
    m_repo->write(QStringLiteral("a.txt"), "new\n");
    QCOMPARE(stashAll(QStringLiteral("New"), false), QString());
    QCOMPARE(pop(old), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("old\n"));
    QCOMPARE(repository().stashes().size(), 1);
    QCOMPARE(repository().stashes().constFirst().message, QStringLiteral("New"));
}

void StashTest::testConflictKeepsIt()
{
    m_repo->write(QStringLiteral("a.txt"), "mine\n");
    QCOMPARE(stashAll(QString(), false), QString());
    m_repo->write(QStringLiteral("a.txt"), "committed meanwhile\n");
    m_repo->commitAll("Second");
    const QString error = pop(repository().stashes().constFirst().commit);
    QVERIFY2(error.contains(QLatin1String("CONFLICT")), qPrintable(error));
    QCOMPARE(repository().stashes().size(), 1);
    QVERIFY(m_repo->status().startsWith(QLatin1String("UU a.txt")));
}

void StashTest::testDrop()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    QCOMPARE(stashAll(QString(), false), QString());
    const QString commit = repository().stashes().constFirst().commit;
    QCOMPARE(repository().dropStash(commit), QString());
    QVERIFY(repository().stashes().isEmpty());
    QCOMPARE(repository().dropStash(commit), QString()); // gone already
    QCOMPARE(pop(commit), QStringLiteral("This stash does not exist any more."));
}

void StashTest::testMenu()
{
    StashMenu menu;
    menu.setRoot(m_repo->root());
    const auto entries = [&menu]() {
        menu.populate();
        QStringList texts;
        const QList<QAction *> actions = menu.actions();
        for (const QAction *action : actions) {
            if (!action->isSeparator()) {
                texts.append(action->text().section(QLatin1Char('\t'), 0, 0));
            }
        }
        return texts;
    };
    QCOMPARE(entries(), QStringList(QStringLiteral("&Stash Changes…")));
    m_repo->write(QStringLiteral("a.txt"), "1\n");
    QCOMPARE(stashAll(QString(), false), QString());
    m_repo->write(QStringLiteral("a.txt"), "2\n");
    QCOMPARE(stashAll(QStringLiteral("Tom & Jerry"), false), QString());
    QCOMPARE(
        entries(),
        QStringList({QStringLiteral("&Stash Changes…"), QStringLiteral("Tom && Jerry"), QStringLiteral("Changes on main"), QStringLiteral("&Delete Stash")}));

    // Pop the older one.
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    QList<QAction *> pops;
    const QList<QAction *> actions = menu.actions();
    for (QAction *action : actions) {
        if (action->objectName() == QLatin1String("gitPopStash")) {
            pops.append(action);
        }
    }
    QCOMPARE(pops.size(), 2);
    pops.at(1)->trigger();
    QVERIFY(changed.wait());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("1\n"));

    // Delete the other one, after a question.
    menu.populate();
    QMenu *deleteMenu = menu.findChild<QMenu *>();
    QVERIFY(deleteMenu);
    QTimer answerer;
    connect(&answerer, &QTimer::timeout, this, []() {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            const QList<QAbstractButton *> buttons = box->buttons();
            for (QAbstractButton *button : buttons) {
                if (button->text() == QLatin1String("Delete")) {
                    button->click();
                }
            }
        }
    });
    answerer.start(20);
    deleteMenu->actions().constFirst()->trigger();
    QVERIFY(repository().stashes().isEmpty());
}

void StashTest::testStashAndSwitch()
{
    m_repo->git("switch -q -c other");
    m_repo->write(QStringLiteral("a.txt"), "other\n");
    m_repo->commitAll("Other");
    m_repo->git("switch -q main");
    m_repo->write(QStringLiteral("a.txt"), "mine\n");

    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    QVERIFY(GitOperations::instance()->start(GitJob::Operation::SwitchBranch, m_repo->root(), {QStringLiteral("other")}, nullptr));
    QVERIFY(changed.wait());
    GitErrorDialog *dialog = nullptr;
    QTRY_VERIFY((dialog = qobject_cast<GitErrorDialog *>(QApplication::activeModalWidget())));
    auto *stash = dialog->findChild<QPushButton *>(QStringLiteral("gitErrorStash"));
    QVERIFY(stash);
    stash->click();
    QTRY_COMPARE(repository().currentBranch(), QStringLiteral("other"));
    QTRY_VERIFY(!GitOperations::instance()->isRunning(m_repo->root()));
    QCOMPARE(m_repo->status(), QString());
    const QList<GitRepository::Stash> stashes = repository().stashes();
    QCOMPARE(stashes.size(), 1);
    QCOMPARE(stashes.constFirst().branch, QStringLiteral("main"));
    QCOMPARE(stashes.constFirst().message, QStringLiteral("Changes on main before switching the branch"));
}

void StashTest::testChosenFiles()
{
    for (const char *name : {"b.txt", "c.txt", "d.txt", "gone.txt"}) {
        m_repo->write(QLatin1String(name), "1\n2\n3\n");
    }
    m_repo->commitAll("More");
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("b.txt"), "staged\n");
    m_repo->write(QStringLiteral("added.txt"), "added\n");
    m_repo->write(QStringLiteral("other added.txt"), "added\n");
    m_repo->git("add -A");
    m_repo->write(QStringLiteral("b.txt"), "staged, then changed\n");
    m_repo->write(QStringLiteral("c.txt"), "changed\n");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    m_repo->write(QStringLiteral("other new.txt"), "new\n");
    QFile::remove(m_repo->path(QStringLiteral("gone.txt")));

    const QStringList chosen{QStringLiteral("a.txt"), QStringLiteral("added.txt"), QStringLiteral("gone.txt"), QStringLiteral("new.txt")};
    QCOMPARE(stashFiles(chosen, QStringLiteral("Some")), QString());
    // The others are as before, also what is staged of them.
    const QString others = QStringLiteral("MM b.txt\n M c.txt\nA  \"other added.txt\"\n?? \"other new.txt\"\n");
    QCOMPARE(m_repo->status(), others);
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("a\n"));
    QCOMPARE(m_repo->read(QStringLiteral("gone.txt")), QByteArray("1\n2\n3\n"));
    QCOMPARE(m_repo->git("show :b.txt"), QStringLiteral("staged"));
    // And they are not in the stash, unlike with "git stash push -- a.txt".
    QCOMPARE(m_repo->git("stash show --include-untracked --name-only"), QStringLiteral("a.txt\nadded.txt\ngone.txt\nnew.txt"));
    QCOMPARE(repository().stashes().constFirst().message, QStringLiteral("Some"));

    QCOMPARE(pop(repository().stashes().constFirst().commit), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("changed\n"));
    QCOMPARE(m_repo->read(QStringLiteral("added.txt")), QByteArray("added\n"));
    QCOMPARE(m_repo->read(QStringLiteral("new.txt")), QByteArray("new\n"));
    QVERIFY(!QFile::exists(m_repo->path(QStringLiteral("gone.txt"))));
    QCOMPARE(m_repo->read(QStringLiteral("b.txt")), QByteArray("staged, then changed\n"));
}

void StashTest::testRenamedAndSpecialNames()
{
    m_repo->write(QStringLiteral("old.txt"), "a text long enough to recognize the file when it is renamed\n");
    const QStringList special{QStringLiteral("[x].txt"), QStringLiteral(":(top)z"), QStringLiteral("Müller & Söhne *.txt")};
    for (const QString &name : special) {
        m_repo->write(name, "1\n");
    }
    m_repo->write(QStringLiteral("x.txt"), "1\n");
    m_repo->commitAll("More");
    m_repo->git("mv old.txt new.txt");
    for (const QString &name : special) {
        m_repo->write(name, "2\n");
    }
    m_repo->write(QStringLiteral("x.txt"), "2\n");
    QCOMPARE(stashFiles(special + QStringList{QStringLiteral("new.txt")}), QString());
    QCOMPARE(m_repo->status(), QStringLiteral(" M x.txt\n")); // "[x].txt" is no pattern
    QVERIFY(QFile::exists(m_repo->path(QStringLiteral("old.txt"))));
    QCOMPARE(pop(repository().stashes().constFirst().commit), QString());
    QVERIFY(!QFile::exists(m_repo->path(QStringLiteral("old.txt"))));
    QVERIFY(QFile::exists(m_repo->path(QStringLiteral("new.txt"))));
    for (const QString &name : special) {
        QCOMPARE(m_repo->read(name), QByteArray("2\n"));
    }
}

void StashTest::testFileWithoutChanges()
{
    // Changed back while the window was open.
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    const QList<GitStatus::Entry> entries = repository().changes().entries();
    m_repo->write(QStringLiteral("a.txt"), "a\n");
    QCOMPARE(repository().stash(entries, QString()), QStringLiteral("These files have no changes to stash."));
    QVERIFY(repository().stashes().isEmpty());
}

void StashTest::testDialogChecks()
{
    m_repo->write(QStringLiteral("dir/b.txt"), "b\n");
    m_repo->commitAll("More");
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("dir/b.txt"), "changed\n");
    m_repo->write(QStringLiteral("dir/new.txt"), "new\n");
    m_repo->write(QStringLiteral("only new/1.txt"), "new\n");
    m_repo->write(QStringLiteral("only new/2.txt"), "new\n");
    const auto checked = [this](const QStringList &paths) {
        const StashDialog dialog(m_repo->root(), nullptr, paths);
        return dialog.checkedPaths();
    };
    QCOMPARE(checked({}), QStringList({QStringLiteral("a.txt"), QStringLiteral("dir/b.txt")}));
    QCOMPARE(checked({QStringLiteral("a.txt")}), QStringList(QStringLiteral("a.txt")));
    QCOMPARE(checked({QStringLiteral("dir/")}), QStringList(QStringLiteral("dir/b.txt")));
    QCOMPARE(checked({QStringLiteral("dir/new.txt")}), QStringList(QStringLiteral("dir/new.txt")));
    QCOMPARE(checked({QStringLiteral("only new/")}), QStringList({QStringLiteral("only new/1.txt"), QStringLiteral("only new/2.txt")}));
}

void StashTest::testDialogStashes()
{
    m_repo->write(QStringLiteral("b.txt"), "b\n");
    m_repo->commitAll("More");
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("b.txt"), "changed\n");
    StashDialog dialog(m_repo->root(), nullptr, {QStringLiteral("b.txt")});
    dialog.show();
    QCOMPARE(dialog.files()->currentPath(), QStringLiteral("b.txt"));
    dialog.setName(QStringLiteral(" Only b "));
    QSignalSpy finished(&dialog, qOverload<const QString &>(&StashDialog::finished));
    dialog.findChild<QPushButton *>(QStringLiteral("gitStashButton"))->click();
    QVERIFY(finished.wait(20000));
    QCOMPARE(finished.constFirst().constFirst().toString(), QString());
    QVERIFY(!dialog.isVisible());
    QCOMPARE(m_repo->status(), QStringLiteral(" M a.txt\n"));
    QCOMPARE(repository().stashes().constFirst().message, QStringLiteral("Only b"));
}

QTEST_MAIN(StashTest)

#include "stashtest.moc"
