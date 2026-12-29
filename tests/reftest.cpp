/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitoperations.h"
#include "gitrepository.h"
#include "refdialogs.h"
#include "testrepository.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>

#include <memory>

class RefTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void testBranchChoices();
    void testBranchWithoutSwitching();
    void testBranchAndSwitch();
    void testTagNames();
    void testTags();
    void testPushTag();

private:
    std::unique_ptr<TestRepository> m_repo;
};

void RefTest::initTestCase()
{
    isolateGit();
}

void RefTest::init()
{
    m_repo = std::make_unique<TestRepository>();
    m_repo->write(QStringLiteral("a.txt"), "a\n");
    m_repo->commitAll("First");
    m_repo->git("tag v0.1");
    m_repo->write(QStringLiteral("a.txt"), "b\n");
    m_repo->commitAll("Second");
    m_repo->git("branch other");
}

void RefTest::testBranchChoices()
{
    NewBranchDialog dialog(m_repo->root());
    auto *base = dialog.findChild<QComboBox *>(QStringLiteral("gitNewBranchBase"));
    QStringList items;
    for (int i = 0; i < base->count(); ++i) {
        items.append(base->itemText(i));
    }
    QCOMPARE(items, QStringList({QStringLiteral("The current commit (main)"), QStringLiteral("other"), QStringLiteral("v0.1")}));
    dialog.setName(QStringLiteral("a b"));
    QVERIFY(!dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled());
    dialog.setName(QStringLiteral("feature/x"));
    QVERIFY(dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled());

    // The name of a tag is possible, with a warning; the same the other way round.
    const auto *warning = dialog.findChild<QLabel *>(QStringLiteral("gitSameNameWarning"));
    QVERIFY(warning->isHidden());
    dialog.setName(QStringLiteral("v0.1"));
    QVERIFY(!warning->isHidden());
    QVERIFY(dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled());
    NewTagDialog tag(m_repo->root());
    warning = tag.findChild<QLabel *>(QStringLiteral("gitSameNameWarning"));
    tag.setName(QStringLiteral("v2"));
    QVERIFY(warning->isHidden());
    tag.setName(QStringLiteral("other"));
    QVERIFY(!warning->isHidden());

    // From the log: a commit is the start.
    const QString first = m_repo->git("rev-parse HEAD~1");
    NewBranchDialog fromLog(m_repo->root(), first);
    QCOMPARE(fromLog.findChild<QComboBox *>(QStringLiteral("gitNewBranchBase"))->currentData().toString(), first);
}

void RefTest::testBranchWithoutSwitching()
{
    NewBranchDialog dialog(m_repo->root());
    dialog.setName(QStringLiteral("old"));
    dialog.setBase(QStringLiteral("v0.1"));
    dialog.setSwitching(false);
    QCOMPARE(dialog.create(), QString());
    QCOMPARE(m_repo->git("rev-parse old"), m_repo->git("rev-parse v0.1^{commit}"));
    QCOMPARE(GitRepository(m_repo->root()).currentBranch(), QStringLiteral("main"));
}

void RefTest::testBranchAndSwitch()
{
    NewBranchDialog dialog(m_repo->root());
    dialog.setName(QStringLiteral("feature/x"));
    dialog.setBase(QStringLiteral("v0.1"));
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    QCOMPARE(dialog.create(), QString());
    QVERIFY(changed.wait());
    QCOMPARE(GitRepository(m_repo->root()).currentBranch(), QStringLiteral("feature/x"));
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("a\n"));
}

void RefTest::testTagNames()
{
    const GitRepository repository(m_repo->root());
    QVERIFY(repository.isValidTagName(QStringLiteral("v1.0")));
    QVERIFY(!repository.isValidTagName(QStringLiteral("v0.1"))); // exists
    QVERIFY(!repository.isValidTagName(QStringLiteral("a b")));
    QVERIFY(!repository.isValidTagName(QStringLiteral("-x")));
    QVERIFY(!repository.isValidTagName(QString()));
}

void RefTest::testTags()
{
    NewTagDialog light(m_repo->root());
    QVERIFY(light.findChild<QCheckBox *>(QStringLiteral("gitNewTagPush"))->isHidden()); // no remote
    light.setName(QStringLiteral("v1.0"));
    QCOMPARE(light.create(), QString());
    QCOMPARE(m_repo->git("cat-file -t v1.0"), QStringLiteral("commit"));

    NewTagDialog annotated(m_repo->root(), m_repo->git("rev-parse HEAD~1"));
    annotated.setName(QStringLiteral("v0.9"));
    annotated.setMessage(QStringLiteral("Almost"));
    QCOMPARE(annotated.create(), QString());
    QCOMPARE(m_repo->git("cat-file -t v0.9"), QStringLiteral("tag"));
    QCOMPARE(m_repo->git("rev-parse v0.9^{commit}"), m_repo->git("rev-parse HEAD~1"));
    QCOMPARE(GitRepository(m_repo->root()).tags().size(), 3);
}

void RefTest::testPushTag()
{
    const QTemporaryDir remote;
    QProcess init;
    init.start(QStringLiteral("git"), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), remote.path()});
    QVERIFY(init.waitForFinished());
    QProcess add;
    add.setWorkingDirectory(m_repo->root());
    add.start(QStringLiteral("git"), {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), remote.path()});
    QVERIFY(add.waitForFinished());
    NewTagDialog dialog(m_repo->root());
    auto *push = dialog.findChild<QCheckBox *>(QStringLiteral("gitNewTagPush"));
    QVERIFY(!push->isHidden());
    QCOMPARE(push->text(), QStringLiteral("&Push the tag to origin"));
    dialog.setName(QStringLiteral("v1.0"));
    dialog.setPushing(true);
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    QCOMPARE(dialog.create(), QString());
    QVERIFY(changed.wait());
    QProcess check;
    check.start(QStringLiteral("git"), {QStringLiteral("--git-dir"), remote.path(), QStringLiteral("tag")});
    QVERIFY(check.waitForFinished());
    QCOMPARE(QString::fromUtf8(check.readAllStandardOutput()).trimmed(), QStringLiteral("v1.0"));
}

QTEST_MAIN(RefTest)

#include "reftest.moc"
