/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitrepository.h"
#include "testrepository.h"

#include <QFile>
#include <QTest>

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

private:
    GitRepository repository() const
    {
        return GitRepository(m_repo->root());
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
    QCOMPARE(repository().putAside(QStringLiteral("Try it"), false), QString());
    QCOMPARE(m_repo->status(), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("a\n"));
    const QList<GitRepository::Stash> stashes = repository().stashes();
    QCOMPARE(stashes.size(), 1);
    QCOMPARE(repository().bringBack(stashes.constFirst().commit), QString());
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
    QCOMPARE(repository().putAside(QString(), false), QString());
    QCOMPARE(m_repo->status(), QStringLiteral("?? new.txt\n"));
    QCOMPARE(repository().putAside(QString(), true), QString());
    QCOMPARE(m_repo->status(), QString());
    QVERIFY(QFile::exists(m_repo->path(QStringLiteral("debug.log")))); // never the ignored ones
    QCOMPARE(repository().bringBack(repository().stashes().constFirst().commit), QString());
    QCOMPARE(m_repo->status(), QStringLiteral("?? new.txt\n"));
}

void StashTest::testNothingToPutAside()
{
    QCOMPARE(repository().putAside(QString(), true), QStringLiteral("There are no changes to put aside."));
    QVERIFY(repository().stashes().isEmpty());
}

void StashTest::testNamesAndBranches()
{
    m_repo->write(QStringLiteral("a.txt"), "1\n");
    QCOMPARE(repository().putAside(QString(), false), QString());
    m_repo->git("switch -q -c feature/x");
    m_repo->write(QStringLiteral("a.txt"), "2\n");
    QCOMPARE(repository().putAside(QStringLiteral("Named: with a colon"), false), QString());
    m_repo->git("switch -q --detach");
    m_repo->write(QStringLiteral("a.txt"), "3\n");
    QCOMPARE(repository().putAside(QString(), false), QString());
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
    QCOMPARE(repository().putAside(QStringLiteral("Old"), false), QString());
    const QString old = repository().stashes().constFirst().commit;
    m_repo->write(QStringLiteral("a.txt"), "new\n");
    QCOMPARE(repository().putAside(QStringLiteral("New"), false), QString());
    QCOMPARE(repository().bringBack(old), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("old\n"));
    QCOMPARE(repository().stashes().size(), 1);
    QCOMPARE(repository().stashes().constFirst().message, QStringLiteral("New"));
}

void StashTest::testConflictKeepsIt()
{
    m_repo->write(QStringLiteral("a.txt"), "mine\n");
    QCOMPARE(repository().putAside(QString(), false), QString());
    m_repo->write(QStringLiteral("a.txt"), "committed meanwhile\n");
    m_repo->commitAll("Second");
    const QString error = repository().bringBack(repository().stashes().constFirst().commit);
    QVERIFY2(error.contains(QLatin1String("CONFLICT")), qPrintable(error));
    QCOMPARE(repository().stashes().size(), 1);
    QVERIFY(m_repo->status().startsWith(QLatin1String("UU a.txt")));
}

void StashTest::testDrop()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    QCOMPARE(repository().putAside(QString(), false), QString());
    const QString commit = repository().stashes().constFirst().commit;
    QCOMPARE(repository().dropStash(commit), QString());
    QVERIFY(repository().stashes().isEmpty());
    QCOMPARE(repository().dropStash(commit), QString()); // gone already
    QCOMPARE(repository().bringBack(commit), QStringLiteral("These changes are no longer put aside."));
}

QTEST_GUILESS_MAIN(StashTest)

#include "stashtest.moc"
