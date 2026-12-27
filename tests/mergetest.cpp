/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "giterrordialog.h"
#include "gitjob.h"
#include "gitrepository.h"
#include "mergedialog.h"
#include "testrepository.h"

#include <KMessageWidget>

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>

#include <memory>

class MergeTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void testDialog();
    void testChangesWarning();
    void testMerge();
    void testSquash();
    void testConflictAndAbort();

private:
    QString merge(const QStringList &arguments, QString *message = nullptr) const
    {
        GitJob job(GitJob::Operation::Merge, m_repo->root(), arguments);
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

    std::unique_ptr<TestRepository> m_repo;
};

void MergeTest::initTestCase()
{
    isolateGit();
}

void MergeTest::init()
{
    m_repo = std::make_unique<TestRepository>();
    m_repo->write(QStringLiteral("a.txt"), "a\n");
    m_repo->commitAll("First");
    m_repo->git("switch -q -c topic");
    m_repo->write(QStringLiteral("b.txt"), "b\n");
    m_repo->commitAll("Topic1");
    m_repo->write(QStringLiteral("c.txt"), "c\n");
    m_repo->commitAll("Topic2");
    m_repo->git("switch -q -c empty main");
    m_repo->git("switch -q main");
}

void MergeTest::testDialog()
{
    MergeDialog dialog(m_repo->root());
    auto *branches = dialog.findChild<QComboBox *>(QStringLiteral("gitMergeBranch"));
    QCOMPARE(branches->count(), 2); // not the current one
    dialog.setBranch(QStringLiteral("topic"));
    QCOMPARE(dialog.findChild<QLabel *>(QStringLiteral("gitMergeCount"))->text(), QStringLiteral("Brings 2 commits."));
    QCOMPARE(dialog.arguments(), QStringList(QStringLiteral("topic")));
    dialog.findChild<QCheckBox *>(QStringLiteral("gitMergeNoFastForward"))->setChecked(true);
    QCOMPARE(dialog.arguments(), QStringList({QStringLiteral("--no-ff"), QStringLiteral("topic")}));
    auto *squash = dialog.findChild<QCheckBox *>(QStringLiteral("gitMergeSquash"));
    squash->setChecked(true);
    QVERIFY(!dialog.findChild<QCheckBox *>(QStringLiteral("gitMergeNoFastForward"))->isEnabled());
    QCOMPARE(dialog.arguments(), QStringList({QStringLiteral("--squash"), QStringLiteral("topic")}));
    dialog.setBranch(QStringLiteral("empty"));
    QCOMPARE(dialog.findChild<QLabel *>(QStringLiteral("gitMergeCount"))->text(), QStringLiteral("Brings no new commits."));
    QVERIFY(dialog.findChild<QPushButton *>() != nullptr);
    QVERIFY(dialog.findChild<KMessageWidget *>(QStringLiteral("gitMergeChanges"))->isHidden());
}

void MergeTest::testChangesWarning()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("untracked.txt"), "untracked\n");
    MergeDialog dialog(m_repo->root());
    auto *warning = dialog.findChild<KMessageWidget *>(QStringLiteral("gitMergeChanges"));
    QVERIFY(!warning->isHidden());
    QVERIFY(warning->text().startsWith(QLatin1String("1 file has changes")));
}

void MergeTest::testMerge()
{
    QString message;
    QCOMPARE(merge({QStringLiteral("--no-ff"), QStringLiteral("topic")}, &message), QString());
    QCOMPARE(message, QStringLiteral("Merged topic into main."));
    QCOMPARE(m_repo->git("log -1 --format=%s"), QStringLiteral("Merge branch 'topic'"));
    QCOMPARE(merge({QStringLiteral("topic")}, &message), QString());
    QCOMPARE(message, QStringLiteral("Nothing to merge: topic brings no new commits."));
}

void MergeTest::testSquash()
{
    QString message;
    QCOMPARE(merge({QStringLiteral("--squash"), QStringLiteral("topic")}, &message), QString());
    QCOMPARE(message, QStringLiteral("The changes of topic are in the files now. Commit them as one commit."));
    QCOMPARE(m_repo->status(), QStringLiteral("A  b.txt\nA  c.txt\n"));
    QCOMPARE(m_repo->git("log -1 --format=%s"), QStringLiteral("First"));
}

void MergeTest::testConflictAndAbort()
{
    m_repo->git("switch -q topic");
    m_repo->write(QStringLiteral("a.txt"), "topic\n");
    m_repo->commitAll("Topic3");
    m_repo->git("switch -q main");
    m_repo->write(QStringLiteral("a.txt"), "main\n");
    m_repo->commitAll("Main");
    const QString error = merge({QStringLiteral("topic")});
    QVERIFY(error.contains(QLatin1String("CONFLICT")));
    QVERIFY(GitErrorDialog::explain(GitJob::Operation::Merge, error).text.contains(QLatin1String("Abort Merge")));
    const GitRepository repository(m_repo->root());
    QCOMPARE(repository.pending(), GitRepository::Pending::Merge);
    QCOMPARE(repository.mergingBranch(), QStringLiteral("topic"));
    QCOMPARE(repository.abortPending(), QString());
    QCOMPARE(repository.pending(), GitRepository::Pending::None);
    QCOMPARE(m_repo->status(), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("main\n"));
}

QTEST_MAIN(MergeTest)

#include "mergetest.moc"
