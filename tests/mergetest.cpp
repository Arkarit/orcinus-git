/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "changeactions.h"
#include "giterrordialog.h"
#include "gitjob.h"
#include "gitoperations.h"
#include "gitrepository.h"
#include "mergedialog.h"
#include "testrepository.h"

#include <KMessageWidget>

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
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
    void testResolveWithOneVersion();
    void testMarkResolved();
    void testDeletedOnOneSide();
    void testConflictActionNames();
    void testNamesAfterPull();
    void testEditConflicts();
    void testKDiff3LeavesNoBackup();
    void testResolvedConflicts();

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

    /// Merges topic into main with a conflict in a.txt.
    void conflict()
    {
        m_repo->git("switch -q topic");
        m_repo->write(QStringLiteral("a.txt"), "topic\n");
        m_repo->commitAll("Topic3");
        m_repo->git("switch -q main");
        m_repo->write(QStringLiteral("a.txt"), "main\n");
        m_repo->commitAll("Main");
        m_repo->git("merge -q topic", true);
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

void MergeTest::testResolveWithOneVersion()
{
    conflict();
    const GitRepository repository(m_repo->root());
    QCOMPARE(repository.resolveWith({QStringLiteral("a.txt")}, GitRepository::Side::Theirs), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("topic\n"));
    QVERIFY(!m_repo->status().contains(QLatin1String("UU")));
    QCOMPARE(repository.abortPending(), QString());
    m_repo->git("merge -q topic", true);
    QCOMPARE(repository.resolveWith({QStringLiteral("a.txt")}, GitRepository::Side::Mine), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("main\n"));
    QVERIFY(!m_repo->status().contains(QLatin1String("UU")));
}

void MergeTest::testMarkResolved()
{
    conflict();
    const GitRepository repository(m_repo->root());
    QVERIFY(GitRepository::hasConflictMarkers(m_repo->path(QStringLiteral("a.txt"))));
    QVERIFY(repository.markResolved({QStringLiteral("a.txt")}).contains(QLatin1String("still has conflict markers")));
    QVERIFY(m_repo->status().startsWith(QLatin1String("UU a.txt")));
    m_repo->write(QStringLiteral("a.txt"), "both\n");
    QCOMPARE(repository.markResolved({QStringLiteral("a.txt")}), QString());
    QCOMPARE(m_repo->status(), QStringLiteral("M  a.txt\nA  b.txt\nA  c.txt\n"));
}

void MergeTest::testDeletedOnOneSide()
{
    m_repo->git("switch -q topic");
    m_repo->git("rm -q a.txt");
    m_repo->commitAll("Deleted");
    m_repo->git("switch -q main");
    m_repo->write(QStringLiteral("a.txt"), "main\n");
    m_repo->commitAll("Main");
    m_repo->git("merge -q topic", true);
    QVERIFY(m_repo->status().startsWith(QLatin1String("UD a.txt")));
    // Their version is the deletion.
    QCOMPARE(GitRepository(m_repo->root()).resolveWith({QStringLiteral("a.txt")}, GitRepository::Side::Theirs), QString());
    QVERIFY(!QFile::exists(m_repo->path(QStringLiteral("a.txt"))));
    QVERIFY(m_repo->status().startsWith(QLatin1String("D  a.txt")));
}

void MergeTest::testConflictActionNames()
{
    ChangeActions changeActions;
    const auto texts = [&]() {
        QStringList result;
        const QList<QAction *> actions = changeActions.actionsFor(m_repo->root(), {{QStringLiteral("a.txt"), KVersionControlPlugin::ConflictingVersion}});
        for (const QAction *action : actions) {
            result.append(action->text());
        }
        return result;
    };
    conflict();
    QCOMPARE(
        texts(),
        QStringList(
            {QStringLiteral("Edit Conflicts…"), QStringLiteral("Use Mine (main)"), QStringLiteral("Use Theirs (topic)"), QStringLiteral("Mark as Resolved")}));
    // A stash that conflicts: no merge in progress.
    QCOMPARE(GitRepository(m_repo->root()).abortPending(), QString());
    m_repo->write(QStringLiteral("a.txt"), "mine\n");
    m_repo->git("stash -q");
    m_repo->write(QStringLiteral("a.txt"), "meanwhile\n");
    m_repo->commitAll("Meanwhile");
    m_repo->git("stash pop -q", true);
    QCOMPARE(texts(),
             QStringList({QStringLiteral("Edit Conflicts…"), QStringLiteral("Use Mine"), QStringLiteral("Use Theirs"), QStringLiteral("Mark as Resolved")}));
}

void MergeTest::testNamesAfterPull()
{
    // The branch has the same name on both sides.
    const QTemporaryDir remote;
    m_repo->git(QByteArray("init -q --bare -b main " + remote.path().toUtf8()).constData());
    m_repo->git(QByteArray("remote add origin " + remote.path().toUtf8()).constData());
    m_repo->write(QStringLiteral("a.txt"), "theirs\n");
    m_repo->commitAll("Theirs");
    m_repo->git("push -q -u origin main");
    m_repo->git("reset -q --hard HEAD~1");
    m_repo->write(QStringLiteral("a.txt"), "mine\n");
    m_repo->commitAll("Mine");
    m_repo->git("pull -q --no-rebase", true);
    QVERIFY(m_repo->status().startsWith(QLatin1String("UU a.txt")));
    QCOMPARE(GitRepository(m_repo->root()).mergingBranch(), QStringLiteral("origin/main"));
    ChangeActions changeActions;
    const QList<QAction *> actions = changeActions.actionsFor(m_repo->root(), {{QStringLiteral("a.txt"), KVersionControlPlugin::ConflictingVersion}});
    QCOMPARE(actions.at(1)->text(), QStringLiteral("Use Mine (main)"));
    QCOMPARE(actions.at(2)->text(), QStringLiteral("Use Theirs (origin/main)"));
}

void MergeTest::testEditConflicts()
{
    // A merge program that takes their version, instead of a window.
    conflict();
    m_repo->git("config merge.tool fake");
    m_repo->git("config mergetool.fake.trustExitCode true");
    QProcess config;
    config.setWorkingDirectory(m_repo->root());
    config.start(QStringLiteral("git"), {QStringLiteral("config"), QStringLiteral("mergetool.fake.cmd"), QStringLiteral("cp \"$REMOTE\" \"$MERGED\"")});
    QVERIFY(config.waitForFinished());
    ChangeActions changeActions;
    const QList<QAction *> actions = changeActions.actionsFor(m_repo->root(), {{QStringLiteral("a.txt"), KVersionControlPlugin::ConflictingVersion}});
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    actions.constFirst()->trigger();
    QVERIFY(changed.wait(20000));
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("topic\n"));
    QVERIFY(!m_repo->status().contains(QLatin1String("UU")));
    QVERIFY(!QFile::exists(m_repo->path(QStringLiteral("a.txt.orig"))));
}

void MergeTest::testKDiff3LeavesNoBackup()
{
    // Like KDiff3: writes a backup file unless told otherwise. The last argument is their version.
    conflict();
    const QTemporaryDir programs;
    const QString program = programs.filePath(QStringLiteral("it's kdiff3"));
    QFile script(program);
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.write(R"(#!/bin/sh
case "$*" in *"--cs CreateBakFiles=0"*) ;; *) cp a.txt a.txt.orig ;; esac
echo $# > "$0.count"
for last; do :; done
cp "$last" a.txt
)");
    script.close();
    QVERIFY(script.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    m_repo->git("config merge.tool kdiff3");
    QProcess config;
    config.setWorkingDirectory(m_repo->root());
    config.start(QStringLiteral("git"), {QStringLiteral("config"), QStringLiteral("mergetool.kdiff3.path"), program});
    QVERIFY(config.waitForFinished());
    ChangeActions changeActions;
    const QList<QAction *> actions = changeActions.actionsFor(m_repo->root(), {{QStringLiteral("a.txt"), KVersionControlPlugin::ConflictingVersion}});
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    actions.constFirst()->trigger();
    QVERIFY(changed.wait(20000));
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("topic\n"));
    QVERIFY(!m_repo->status().contains(QLatin1String("UU")));
    QVERIFY(!QFile::exists(m_repo->path(QStringLiteral("a.txt.orig"))));
    QFile count(program + QStringLiteral(".count"));
    QVERIFY(count.open(QIODevice::ReadOnly));
    QCOMPARE(count.readAll().trimmed(), QByteArray("14")); // three versions, not two
}

void MergeTest::testResolvedConflicts()
{
    const QStringList names{QStringLiteral("deleted.txt"),
                            QStringLiteral("editor.txt"),
                            QStringLiteral("kept.txt"),
                            QStringLiteral("later.txt"),
                            QStringLiteral("manual.txt"),
                            QStringLiteral("mine ä.txt"),
                            QStringLiteral("open.txt"),
                            QStringLiteral("theirs.txt")};
    const auto writeAll = [this, &names](const QByteArray &content) {
        for (const QString &name : names) {
            m_repo->write(name, content);
        }
        m_repo->write(QStringLiteral("binary.bin"), QByteArray("\0", 1) + content);
    };
    writeAll("base\n");
    m_repo->commitAll("Base");
    m_repo->git("switch -q -c other");
    writeAll("theirs\n");
    m_repo->git("rm -q -f deleted.txt kept.txt");
    m_repo->commitAll("Other");
    m_repo->git("switch -q main");
    writeAll("mine\n");
    m_repo->commitAll("Main");
    const GitRepository repository(m_repo->root());
    QVERIFY(repository.resolvedConflicts().isEmpty());

    m_repo->git("merge -q other", true);
    QVERIFY(repository.resolvedConflicts().isEmpty()); // nor the binary file, which has no markers
    QCOMPARE(repository.preparedMessage(), QStringLiteral("Merge branch 'other'"));

    QCOMPARE(repository.resolveWith({QStringLiteral("deleted.txt"), QStringLiteral("theirs.txt")}, GitRepository::Side::Theirs), QString());
    QCOMPARE(repository.resolveWith({QStringLiteral("kept.txt"), QStringLiteral("mine ä.txt"), QStringLiteral("later.txt")}, GitRepository::Side::Mine),
             QString());
    m_repo->write(QStringLiteral("manual.txt"), "both\n");
    QCOMPARE(repository.markResolved({QStringLiteral("manual.txt")}), QString());
    m_repo->write(QStringLiteral("editor.txt"), "theirs\n"); // not marked as resolved
    m_repo->write(QStringLiteral("later.txt"), "changed after all\n");
    const QStringList expected{QStringLiteral("- deleted.txt: Resolved by deleting the file"),
                               QStringLiteral("- editor.txt: Resolved using theirs"),
                               QStringLiteral("- kept.txt: Resolved using mine"),
                               QStringLiteral("- later.txt: Resolved manually"),
                               QStringLiteral("- manual.txt: Resolved manually"),
                               QStringLiteral("- mine ä.txt: Resolved using mine"),
                               QStringLiteral("- theirs.txt: Resolved using theirs")};
    QCOMPARE(repository.resolvedConflicts(), expected);
    QCOMPARE(repository.preparedMessage(), QStringLiteral("Merge branch 'other'\n\nMerged with conflicts:\n") + expected.join(QLatin1Char('\n')));

    m_repo->git("merge --abort");
    QVERIFY(repository.resolvedConflicts().isEmpty());

    m_repo->git("restore later.txt"); // the abort keeps what was changed after "Use Mine"
    QCOMPARE(m_repo->status(), QString());

    // The same for a cherry-pick, with another title.
    m_repo->git("cherry-pick other", true);
    QCOMPARE(repository.resolveWith({QStringLiteral("theirs.txt")}, GitRepository::Side::Theirs), QString());
    QCOMPARE(repository.preparedMessage(), QStringLiteral("Other\n\nResolved conflicts:\n- theirs.txt: Resolved using theirs"));
}

QTEST_MAIN(MergeTest)

#include "mergetest.moc"
