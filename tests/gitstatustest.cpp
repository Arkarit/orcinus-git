/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitstatus.h"

#include <QTest>

class GitStatusTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testStatesOfFiles_data();
    void testStatesOfFiles();
    void testFolders();
    void testUntrackedMarksFolders();
    void testStagedAndUnstaged();
    void testBranch();
};

namespace
{
QByteArray record(const char *text)
{
    return QByteArray(text) + '\0';
}

// The output of `git status --porcelain=v2 -z --ignored` for a small working tree.
QByteArray sampleOutput()
{
    return record("1 .M N... 100644 100644 100644 1111111 1111111 modified.txt") //
        + record("1 M. N... 100644 100644 100644 1111111 2222222 staged.txt") //
        + record("1 MM N... 100644 100644 100644 1111111 2222222 both.txt") //
        + record("1 A. N... 000000 100644 100644 0000000 2222222 added.txt") //
        + record("1 AM N... 000000 100644 100644 0000000 2222222 added-changed.txt") //
        + record("1 .A N... 000000 000000 100644 0000000 0000000 intent.txt") //
        + record("1 D. N... 100644 000000 000000 1111111 0000000 removed.txt") //
        + record("1 .D N... 100644 100644 000000 1111111 1111111 missing.txt") //
        + record("2 R. N... 100644 100644 100644 1111111 1111111 R100 new name.txt") + record("old name.txt") //
        + record("u UU N... 100644 100644 100644 100644 1111111 2222222 3333333 conflict.txt") //
        + record("1 .M N... 100644 100644 100644 1111111 1111111 sub/deep/changed.txt") //
        + record("1 M. N... 100644 100644 100644 1111111 2222222 staged-only/file.txt") //
        + record("? new.txt") //
        + record("? newfolder/") //
        + record("! build/");
}
}

void GitStatusTest::testStatesOfFiles_data()
{
    QTest::addColumn<QString>("path");
    QTest::addColumn<int>("version");

    QTest::newRow("unstaged") << QStringLiteral("modified.txt") << int(KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QTest::newRow("staged") << QStringLiteral("staged.txt") << int(KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QTest::newRow("staged and unstaged") << QStringLiteral("both.txt") << int(KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QTest::newRow("added") << QStringLiteral("added.txt") << int(KVersionControlPlugin::AddedVersion);
    QTest::newRow("added, changed since") << QStringLiteral("added-changed.txt") << int(KVersionControlPlugin::AddedVersion);
    QTest::newRow("intent to add") << QStringLiteral("intent.txt") << int(KVersionControlPlugin::AddedVersion);
    QTest::newRow("removed") << QStringLiteral("removed.txt") << int(KVersionControlPlugin::RemovedVersion);
    QTest::newRow("missing") << QStringLiteral("missing.txt") << int(KVersionControlPlugin::RemovedVersion);
    QTest::newRow("renamed, with space") << QStringLiteral("new name.txt") << int(KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QTest::newRow("original of a rename is no entry") << QStringLiteral("old name.txt") << int(KVersionControlPlugin::NormalVersion);
    QTest::newRow("conflict") << QStringLiteral("conflict.txt") << int(KVersionControlPlugin::ConflictingVersion);
    QTest::newRow("new") << QStringLiteral("new.txt") << int(KVersionControlPlugin::UnversionedVersion);
    QTest::newRow("in a new folder") << QStringLiteral("newfolder/a.txt") << int(KVersionControlPlugin::UnversionedVersion);
    QTest::newRow("in an ignored folder") << QStringLiteral("build/x/y.o") << int(KVersionControlPlugin::IgnoredVersion);
    QTest::newRow("unchanged") << QStringLiteral("README.md") << int(KVersionControlPlugin::NormalVersion);
}

void GitStatusTest::testStatesOfFiles()
{
    QFETCH(QString, path);
    QFETCH(int, version);
    QCOMPARE(int(GitStatus::parse(sampleOutput()).versionOf(path, false)), version);
}

void GitStatusTest::testFolders()
{
    const GitStatus status = GitStatus::parse(sampleOutput());
    // Folders that git reports as a whole.
    QCOMPARE(status.versionOf(QStringLiteral("newfolder"), true), KVersionControlPlugin::UnversionedVersion);
    QCOMPARE(status.versionOf(QStringLiteral("build"), true), KVersionControlPlugin::IgnoredVersion);
    // Folders show the most important change below them.
    QCOMPARE(status.versionOf(QStringLiteral("sub"), true), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QCOMPARE(status.versionOf(QStringLiteral("sub/deep"), true), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QCOMPARE(status.versionOf(QStringLiteral("staged-only"), true), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QCOMPARE(status.versionOf(QString(), true), KVersionControlPlugin::ConflictingVersion);
    QCOMPARE(status.versionOf(QStringLiteral("untouched"), true), KVersionControlPlugin::NormalVersion);
    // A prefix of a name is not a parent folder.
    QCOMPARE(status.versionOf(QStringLiteral("su"), true), KVersionControlPlugin::NormalVersion);
}

void GitStatusTest::testUntrackedMarksFolders()
{
    // src has only an untracked file, new is untracked as a whole, docs has a change.
    const GitStatus status = GitStatus::parse(record("? src/new.py") + record("? new/") + record("1 .M N... 100644 100644 100644 1111111 1111111 docs/a.txt")
                                              + record("? docs/b.txt"));
    // Off (the default): only changes that can be committed mark folders.
    QCOMPARE(status.versionOf(QStringLiteral("src"), true), KVersionControlPlugin::NormalVersion);
    QCOMPARE(status.versionOf(QStringLiteral("new"), true), KVersionControlPlugin::UnversionedVersion);
    QCOMPARE(status.versionOf(QStringLiteral("docs"), true), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    // On: untracked files and folders mark them as well.
    QCOMPARE(status.versionOf(QStringLiteral("src"), true, true), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QCOMPARE(status.versionOf(QStringLiteral("new"), true, true), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QCOMPARE(status.versionOf(QStringLiteral("new/deeper"), true, true), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QCOMPARE(status.versionOf(QString(), true, true), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    // Files keep their own state.
    QCOMPARE(status.versionOf(QStringLiteral("src/new.py"), false, true), KVersionControlPlugin::UnversionedVersion);
    QCOMPARE(status.versionOf(QStringLiteral("new/x.txt"), false, true), KVersionControlPlugin::UnversionedVersion);
}

void GitStatusTest::testStagedAndUnstaged()
{
    const QList<GitStatus::Entry> entries = GitStatus::parse(sampleOutput()).sortedEntries();
    QHash<QString, GitStatus::Entry> byPath;
    for (const GitStatus::Entry &entry : entries) {
        byPath.insert(entry.path, entry);
    }
    QCOMPARE(entries.constFirst().path, QStringLiteral("added-changed.txt"));
    // Only a changed file can be committed in part.
    QVERIFY(byPath[QStringLiteral("both.txt")].isPartlyStaged());
    QVERIFY(!byPath[QStringLiteral("staged.txt")].isPartlyStaged());
    QVERIFY(!byPath[QStringLiteral("added-changed.txt")].isPartlyStaged());
    QVERIFY(!byPath[QStringLiteral("conflict.txt")].isPartlyStaged());
    QVERIFY(byPath[QStringLiteral("both.txt")].staged && byPath[QStringLiteral("both.txt")].unstaged);
    QVERIFY(byPath[QStringLiteral("staged.txt")].staged && !byPath[QStringLiteral("staged.txt")].unstaged);
    QVERIFY(!byPath[QStringLiteral("modified.txt")].staged && byPath[QStringLiteral("modified.txt")].unstaged);
    QCOMPARE(byPath[QStringLiteral("new name.txt")].originalPath, QStringLiteral("old name.txt"));
}

void GitStatusTest::testBranch()
{
    const GitStatus::Branch branch = GitStatus::parse(record("# branch.oid abc") + record("# branch.head main") + record("# branch.upstream origin/main")
                                                      + record("# branch.ab +2 -13") + sampleOutput())
                                         .branch();
    QCOMPARE(branch.name, QStringLiteral("main"));
    QCOMPARE(branch.commit, QStringLiteral("abc"));
    QCOMPARE(branch.upstream, QStringLiteral("origin/main"));
    QVERIFY(branch.upstreamExists);
    QCOMPARE(branch.ahead, 2);
    QCOMPARE(branch.behind, 13);

    const GitStatus::Branch detached = GitStatus::parse(record("# branch.oid (initial)") + record("# branch.head (detached)")).branch();
    QCOMPARE(detached.name, QString());
    QCOMPARE(detached.commit, QString());
    QVERIFY(!detached.upstreamExists);
}

QTEST_GUILESS_MAIN(GitStatusTest)

#include "gitstatustest.moc"
