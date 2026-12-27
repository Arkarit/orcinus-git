/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "giterrordialog.h"
#include "gitjob.h"
#include "gitoperations.h"
#include "gitrepository.h"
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

    void testPutAsideAndBringBack();
    void testUntracked();
    void testNothingToPutAside();
    void testNamesAndBranches();
    void testOlderOneAfterNewerOnes();
    void testConflictKeepsIt();
    void testDrop();
    void testMenu();
    void testPutAsideAndSwitch();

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
    QString putAside(const QString &name, bool untracked, QString *message = nullptr) const
    {
        QStringList arguments;
        if (untracked) {
            arguments.append(QStringLiteral("--include-untracked"));
        }
        if (!name.isEmpty()) {
            arguments += {QStringLiteral("--message"), name};
        }
        return run(GitJob::Operation::PutAside, arguments, message);
    }
    QString bringBack(const QString &commit) const
    {
        return run(GitJob::Operation::BringBack, {commit});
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

void StashTest::testPutAsideAndBringBack()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    QCOMPARE(putAside(QStringLiteral("Try it"), false), QString());
    QCOMPARE(m_repo->status(), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("a\n"));
    const QList<GitRepository::Stash> stashes = repository().stashes();
    QCOMPARE(stashes.size(), 1);
    QCOMPARE(bringBack(stashes.constFirst().commit), QString());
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
    QCOMPARE(putAside(QString(), false), QString());
    QCOMPARE(m_repo->status(), QStringLiteral("?? new.txt\n"));
    QCOMPARE(putAside(QString(), true), QString());
    QCOMPARE(m_repo->status(), QString());
    QVERIFY(QFile::exists(m_repo->path(QStringLiteral("debug.log")))); // never the ignored ones
    QCOMPARE(bringBack(repository().stashes().constFirst().commit), QString());
    QCOMPARE(m_repo->status(), QStringLiteral("?? new.txt\n"));
}

void StashTest::testNothingToPutAside()
{
    QString message;
    QCOMPARE(putAside(QString(), true, &message), QString());
    QVERIFY(message.endsWith(QLatin1String(" has no changes to put aside.")));
    QVERIFY(repository().stashes().isEmpty());
}

void StashTest::testNamesAndBranches()
{
    m_repo->write(QStringLiteral("a.txt"), "1\n");
    QCOMPARE(putAside(QString(), false), QString());
    m_repo->git("switch -q -c feature/x");
    m_repo->write(QStringLiteral("a.txt"), "2\n");
    QCOMPARE(putAside(QStringLiteral("Named: with a colon"), false), QString());
    m_repo->git("switch -q --detach");
    m_repo->write(QStringLiteral("a.txt"), "3\n");
    QCOMPARE(putAside(QString(), false), QString());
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
    QCOMPARE(putAside(QStringLiteral("Old"), false), QString());
    const QString old = repository().stashes().constFirst().commit;
    m_repo->write(QStringLiteral("a.txt"), "new\n");
    QCOMPARE(putAside(QStringLiteral("New"), false), QString());
    QCOMPARE(bringBack(old), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("old\n"));
    QCOMPARE(repository().stashes().size(), 1);
    QCOMPARE(repository().stashes().constFirst().message, QStringLiteral("New"));
}

void StashTest::testConflictKeepsIt()
{
    m_repo->write(QStringLiteral("a.txt"), "mine\n");
    QCOMPARE(putAside(QString(), false), QString());
    m_repo->write(QStringLiteral("a.txt"), "committed meanwhile\n");
    m_repo->commitAll("Second");
    const QString error = bringBack(repository().stashes().constFirst().commit);
    QVERIFY2(error.contains(QLatin1String("CONFLICT")), qPrintable(error));
    QCOMPARE(repository().stashes().size(), 1);
    QVERIFY(m_repo->status().startsWith(QLatin1String("UU a.txt")));
}

void StashTest::testDrop()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    QCOMPARE(putAside(QString(), false), QString());
    const QString commit = repository().stashes().constFirst().commit;
    QCOMPARE(repository().dropStash(commit), QString());
    QVERIFY(repository().stashes().isEmpty());
    QCOMPARE(repository().dropStash(commit), QString()); // gone already
    QCOMPARE(bringBack(commit), QStringLiteral("These changes are no longer put aside."));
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
    QCOMPARE(entries(), QStringList(QStringLiteral("Put Changes &Aside…")));
    m_repo->write(QStringLiteral("a.txt"), "1\n");
    QCOMPARE(putAside(QString(), false), QString());
    m_repo->write(QStringLiteral("a.txt"), "2\n");
    QCOMPARE(putAside(QStringLiteral("Tom & Jerry"), false), QString());
    QCOMPARE(
        entries(),
        QStringList({QStringLiteral("Put Changes &Aside…"), QStringLiteral("Tom && Jerry"), QStringLiteral("Changes on main"), QStringLiteral("&Delete")}));

    // Bring back the older one.
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    QList<QAction *> bringBack;
    const QList<QAction *> actions = menu.actions();
    for (QAction *action : actions) {
        if (action->objectName() == QLatin1String("gitBringBack")) {
            bringBack.append(action);
        }
    }
    QCOMPARE(bringBack.size(), 2);
    bringBack.at(1)->trigger();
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

void StashTest::testPutAsideAndSwitch()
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
    auto *putAside = dialog->findChild<QPushButton *>(QStringLiteral("gitErrorPutAside"));
    QVERIFY(putAside);
    putAside->click();
    QTRY_COMPARE(repository().currentBranch(), QStringLiteral("other"));
    QTRY_VERIFY(!GitOperations::instance()->isRunning(m_repo->root()));
    QCOMPARE(m_repo->status(), QString());
    const QList<GitRepository::Stash> stashes = repository().stashes();
    QCOMPARE(stashes.size(), 1);
    QCOMPARE(stashes.constFirst().branch, QStringLiteral("main"));
    QCOMPARE(stashes.constFirst().message, QStringLiteral("Changes on main before switching the branch"));
}

QTEST_MAIN(StashTest)

#include "stashtest.moc"
