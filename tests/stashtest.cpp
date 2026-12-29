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
#include "stashwindow.h"
#include "testrepository.h"

#include <QAbstractButton>
#include <QApplication>
#include <QFile>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>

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
    void testListShowsContent();
    void testListAppliesAndDeletes();
    void testStashAndSwitch_data();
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
    QCOMPARE(entries(), QStringList({QStringLiteral("&Stash Changes…"), QStringLiteral("Stash &List…")}));
    QVERIFY(!menu.actions().constLast()->isEnabled());
    m_repo->write(QStringLiteral("a.txt"), "1\n");
    QCOMPARE(stashAll(QString(), false), QString());
    m_repo->write(QStringLiteral("a.txt"), "2\n");
    QCOMPARE(stashAll(QStringLiteral("Tom & Jerry"), false), QString());
    QCOMPARE(entries(), QStringList({QStringLiteral("&Stash Changes…"), QStringLiteral("&Pop “Tom && Jerry”"), QStringLiteral("Stash &List…")}));

    // Pop the newest one.
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    menu.actions().at(1)->trigger();
    QVERIFY(changed.wait());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("2\n"));
    QCOMPARE(entries().at(1), QStringLiteral("&Pop “Changes on main”"));
}

void StashTest::testListShowsContent()
{
    m_repo->write(QStringLiteral("a.txt"), "1\n");
    QCOMPARE(stashAll(QString(), false), QString());
    m_repo->write(QStringLiteral("a.txt"), "2\n");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    QCOMPARE(stashAll(QStringLiteral("Second"), true), QString());

    StashWindow window(m_repo->root());
    window.show(); // the diff is only read while it is visible
    QCOMPARE(window.stashes()->topLevelItemCount(), 2);
    QCOMPARE(window.stashes()->currentItem()->text(0), QStringLiteral("Second"));
    QCOMPARE(window.stashes()->currentItem()->text(1), QStringLiteral("main"));
    QCOMPARE(window.files()->topLevelItemCount(), 2);
    QTRY_VERIFY(window.diffText().contains(QLatin1String("-a\n+2\n")));
    // Git shows untracked files only when asked for them.
    QCOMPARE(window.files()->topLevelItem(1)->text(0), QStringLiteral("new.txt"));
    QCOMPARE(window.files()->topLevelItem(1)->text(1), QStringLiteral("Untracked"));
    window.files()->setCurrentItem(window.files()->topLevelItem(1));
    QTRY_VERIFY(window.diffText().contains(QLatin1String("+new\n")));
    window.stashes()->setCurrentItem(window.stashes()->topLevelItem(1));
    QCOMPARE(window.files()->topLevelItemCount(), 1);
    QTRY_VERIFY(window.diffText().contains(QLatin1String("-a\n+1\n")));

    window.stashes()->setCurrentItem(window.stashes()->topLevelItem(0));
    window.findChild<QAction *>(QStringLiteral("gitStashView"))->trigger();
    const auto *view = window.findChild<QDialog *>(QStringLiteral("gitDiffWindow"));
    QVERIFY(view);
    const auto *text = view->findChild<QPlainTextEdit *>();
    QTRY_VERIFY(text->toPlainText().contains(QLatin1String("+2\n")) && text->toPlainText().contains(QLatin1String("+new\n")));
}

void StashTest::testListAppliesAndDeletes()
{
    m_repo->write(QStringLiteral("a.txt"), "1\n");
    QCOMPARE(stashAll(QStringLiteral("Old"), false), QString());
    m_repo->write(QStringLiteral("a.txt"), "2\n");
    QCOMPARE(stashAll(QStringLiteral("New"), false), QString());
    StashWindow window(m_repo->root());
    window.show();
    QMenu menu;
    window.fillMenu(&menu);
    QStringList names;
    const QList<QAction *> actions = menu.actions();
    for (const QAction *action : actions) {
        if (!action->isSeparator()) {
            names.append(QString(action->text()).remove(QLatin1Char('&')));
        }
    }
    QCOMPARE(names, QStringList({QStringLiteral("View"), QStringLiteral("Apply"), QStringLiteral("Apply and Delete"), QStringLiteral("Delete…")}));

    // Applying the older one keeps it, and it stays the current one.
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    window.stashes()->setCurrentItem(window.stashes()->topLevelItem(1));
    window.findChild<QPushButton *>(QStringLiteral("gitStashApplyButton"))->click();
    QVERIFY(changed.wait());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("1\n"));
    QCOMPARE(window.stashes()->topLevelItemCount(), 2);
    QCOMPARE(window.stashes()->currentItem()->text(0), QStringLiteral("Old"));
    QVERIFY(window.findChild<QLabel *>(QStringLiteral("gitStashListStatus"))->text().endsWith(QLatin1String("The stash is kept.")));

    m_repo->git("checkout -q a.txt");
    window.findChild<QPushButton *>(QStringLiteral("gitStashApplyAndDeleteButton"))->click();
    QVERIFY(changed.wait());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("1\n"));
    QCOMPARE(window.stashes()->topLevelItemCount(), 1);
    QCOMPARE(window.stashes()->currentItem()->text(0), QStringLiteral("New"));

    // Delete asks first.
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
    window.findChild<QPushButton *>(QStringLiteral("gitStashDeleteButton"))->click();
    QVERIFY(repository().stashes().isEmpty());
    QCOMPARE(window.stashes()->topLevelItemCount(), 0);
    QCOMPARE(window.files()->topLevelItemCount(), 0);
    QTRY_COMPARE(window.diffText(), QString());
    QVERIFY(!window.findChild<QPushButton *>(QStringLiteral("gitStashApplyButton"))->isEnabled());
}

void StashTest::testStashAndSwitch_data()
{
    QTest::addColumn<QStringList>("arguments");
    QTest::addColumn<QString>("branch");
    QTest::addColumn<QString>("name");
    QTest::newRow("branch") << QStringList(QStringLiteral("other")) << QStringLiteral("other") << QStringLiteral("Before switching from main to other");
    QTest::newRow("new branch") << QStringList({QStringLiteral("--create"), QStringLiteral("feature/x"), QStringLiteral("other")})
                                << QStringLiteral("feature/x") << QStringLiteral("Before switching from main to feature/x");
}

void StashTest::testStashAndSwitch()
{
    QFETCH(const QStringList, arguments);
    QFETCH(const QString, branch);
    QFETCH(const QString, name);
    m_repo->git("switch -q -c other");
    m_repo->write(QStringLiteral("a.txt"), "other\n");
    m_repo->commitAll("Other");
    m_repo->git("switch -q main");
    m_repo->write(QStringLiteral("a.txt"), "mine\n");

    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    QVERIFY(GitOperations::instance()->start(GitJob::Operation::SwitchBranch, m_repo->root(), arguments, nullptr));
    QVERIFY(changed.wait());
    GitErrorDialog *dialog = nullptr;
    QTRY_VERIFY((dialog = qobject_cast<GitErrorDialog *>(QApplication::activeModalWidget())));
    auto *stash = dialog->findChild<QPushButton *>(QStringLiteral("gitErrorStash"));
    QVERIFY(stash);
    stash->click();
    QTRY_COMPARE(repository().currentBranch(), branch);
    QTRY_VERIFY(!GitOperations::instance()->isRunning(m_repo->root()));
    QCOMPARE(m_repo->status(), QString());
    const QList<GitRepository::Stash> stashes = repository().stashes();
    QCOMPARE(stashes.size(), 1);
    QCOMPARE(stashes.constFirst().branch, QStringLiteral("main"));
    QCOMPARE(stashes.constFirst().message, name);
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
