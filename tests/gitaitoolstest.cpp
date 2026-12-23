/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// The tools for the AI agent (Orcinus plugin API 0.4) against throwaway repositories.

#include "gitaitools.h"
#include "commitdraft.h"
#include "testrepository.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTest>

using Orcinus::AiToolCall;
using Orcinus::AiToolInfo;

namespace
{
struct Result {
    bool done = false;
    bool error = false;
    QJsonObject value;
    QString notice;
};

/// Calls the tool @p id and waits for the answer.
Result call(const QString &id, const QJsonObject &arguments, Orcinus::WindowContext *context, int timeout = 30000)
{
    AiToolCall toolCall(id, arguments);
    Result result;
    QObject::connect(&toolCall, &AiToolCall::done, [&result](const QJsonObject &value, bool error, const QString &notice) {
        result = {true, error, value, notice};
    });
    GitAiTools::call(&toolCall, context);
    if (!QTest::qWaitFor(
            [&result]() {
                return result.done;
            },
            timeout)) {
        qWarning() << "no answer from" << id;
    }
    return result;
}

QStringList states(const Result &result)
{
    QStringList list;
    const QJsonArray changes = result.value.value(QLatin1String("changes")).toArray();
    for (const QJsonValue &change : changes) {
        list.append(change.toObject().value(QLatin1String("path")).toString() + QLatin1Char('=') + change.toObject().value(QLatin1String("state")).toString());
    }
    return list;
}

QString runGit(const QString &directory, const QStringList &arguments)
{
    QProcess process;
    process.setWorkingDirectory(directory);
    process.start(QStringLiteral("git"), arguments);
    process.waitForFinished();
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}
}

class GitAiToolsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void testTheTools();
    void testWhichRepository();
    void testReading();
    void testAddAndCommit();
    void testSetCommitMessage();
    void testBranches();
    void testPush();
};

void GitAiToolsTest::initTestCase()
{
    isolateGit();
}

void GitAiToolsTest::testTheTools()
{
    const QList<AiToolInfo> tools = GitAiTools::tools();
    QStringList ids;
    static const QRegularExpression valid(QStringLiteral("^[a-z0-9][a-z0-9_]{0,39}$"));
    for (const AiToolInfo &tool : tools) {
        QVERIFY2(valid.match(tool.id()).hasMatch(), qPrintable(tool.id()));
        QVERIFY(!tool.title().isEmpty());
        QVERIFY(!tool.description().isEmpty());
        // Every tool can be pointed at a repository; required ones are properties.
        QVERIFY(tool.properties().contains(QLatin1String("path")));
        for (const QString &required : tool.required()) {
            QVERIFY(tool.properties().contains(required));
        }
        ids.append(tool.id());
    }
    ids.removeDuplicates();
    QCOMPARE(ids.size(), tools.size());
    auto kind = [&tools](const QString &id) {
        for (const AiToolInfo &tool : tools) {
            if (tool.id() == id) {
                return tool.kind();
            }
        }
        return AiToolInfo::Kind::Read;
    };
    QCOMPARE(kind(QStringLiteral("status")), AiToolInfo::Kind::Read);
    QCOMPARE(kind(QStringLiteral("diff")), AiToolInfo::Kind::Read);
    QCOMPARE(kind(QStringLiteral("commit")), AiToolInfo::Kind::LocalChange);
    // Only fills the user's form: allowed without asking, also in a read-only mode.
    QCOMPARE(kind(QStringLiteral("set_commit_message")), AiToolInfo::Kind::Read);
    QCOMPARE(kind(QStringLiteral("lfs_track")), AiToolInfo::Kind::LocalChange);
    QCOMPARE(kind(QStringLiteral("push")), AiToolInfo::Kind::Remote);
    QCOMPARE(kind(QStringLiteral("pull")), AiToolInfo::Kind::Remote);
    QCOMPARE(kind(QStringLiteral("lfs_lock")), AiToolInfo::Kind::Remote);
}

void GitAiToolsTest::testWhichRepository()
{
    TestRepository repository;
    repository.write(QStringLiteral("sub/a.txt"), "a\n");
    repository.commitAll("first");
    FakeContext context;

    // Neither a path nor a local folder in the window.
    Result result = call(QStringLiteral("status"), {}, &context);
    QVERIFY(result.error);
    QVERIFY(result.value.value(QLatin1String("error")).toString().contains(QLatin1String("path")));

    // The window's folder, a subfolder, a file: the same repository.
    context.setUrl(QUrl::fromLocalFile(repository.path(QStringLiteral("sub"))));
    result = call(QStringLiteral("status"), {}, &context);
    QVERIFY(!result.error);
    QCOMPARE(result.value.value(QLatin1String("root")).toString(), repository.root());
    result = call(QStringLiteral("status"), {{QStringLiteral("path"), repository.path(QStringLiteral("sub/a.txt"))}}, nullptr);
    QCOMPARE(result.value.value(QLatin1String("root")).toString(), repository.root());

    // Not a repository, relative, missing.
    QTemporaryDir plain;
    result = call(QStringLiteral("status"), {{QStringLiteral("path"), plain.path()}}, nullptr);
    QVERIFY(result.error);
    QVERIFY(result.value.value(QLatin1String("error")).toString().contains(QLatin1String("not in a Git repository")));
    QVERIFY(call(QStringLiteral("status"), {{QStringLiteral("path"), QStringLiteral("sub")}}, nullptr).error);
    QVERIFY(call(QStringLiteral("status"), {{QStringLiteral("path"), repository.path(QStringLiteral("nothing"))}}, nullptr).error);

    // Files outside of it are refused before git runs.
    result = call(QStringLiteral("add"), {{QStringLiteral("files"), QJsonArray{QStringLiteral("../outside.txt")}}}, &context);
    QVERIFY(result.error);
    QVERIFY(result.value.value(QLatin1String("error")).toString().contains(QLatin1String("not inside")));
    result = call(QStringLiteral("add"), {{QStringLiteral("files"), QJsonArray{QString(plain.path() + QStringLiteral("/x.txt"))}}}, &context);
    QVERIFY(result.error);
}

void GitAiToolsTest::testReading()
{
    TestRepository repository;
    repository.write(QStringLiteral("a.txt"), "one\n");
    repository.write(QStringLiteral("b.txt"), "b\n");
    repository.commitAll("first");
    repository.write(QStringLiteral("a.txt"), "two\n");
    repository.write(QStringLiteral("new.txt"), "new\n");
    repository.git("rm -q b.txt");
    FakeContext context;
    context.setUrl(QUrl::fromLocalFile(repository.root()));

    Result result = call(QStringLiteral("status"), {}, &context);
    QVERIFY(!result.error);
    QCOMPARE(result.value.value(QLatin1String("branch")).toString(), QStringLiteral("main"));
    const QStringList found = states(result);
    QVERIFY2(found.contains(QStringLiteral("a.txt=modified")), qPrintable(found.join(QLatin1Char(' '))));
    QVERIFY(found.contains(QStringLiteral("b.txt=deleted")));
    QVERIFY(found.contains(QStringLiteral("new.txt=not versioned")));

    result = call(QStringLiteral("diff"), {{QStringLiteral("files"), QJsonArray{QStringLiteral("a.txt")}}}, &context);
    QVERIFY(!result.error);
    const QString text = result.value.value(QLatin1String("diff")).toString();
    QVERIFY2(text.contains(QLatin1String("-one")) && text.contains(QLatin1String("+two")), qPrintable(text));
    QCOMPARE(result.value.value(QLatin1String("files")).toInt(), 1);
    // Absolute paths work as well.
    result = call(QStringLiteral("diff"), {{QStringLiteral("files"), QJsonArray{repository.path(QStringLiteral("a.txt"))}}}, &context);
    QCOMPARE(result.value.value(QLatin1String("files")).toInt(), 1);

    result = call(QStringLiteral("log"), {{QStringLiteral("count"), 5}}, &context);
    const QJsonArray commits = result.value.value(QLatin1String("commits")).toArray();
    QCOMPARE(commits.size(), 1);
    QCOMPARE(commits.first().toObject().value(QLatin1String("subject")).toString(), QStringLiteral("first"));

    result = call(QStringLiteral("lfs_status"), {}, &context);
    QVERIFY(!result.error);
    QCOMPARE(result.value.value(QLatin1String("usesLfs")).toBool(), false);
}

void GitAiToolsTest::testAddAndCommit()
{
    TestRepository repository;
    repository.write(QStringLiteral("a.txt"), "one\n");
    repository.commitAll("first");
    repository.write(QStringLiteral("a.txt"), "two\n");
    repository.write(QStringLiteral("other.txt"), "other\n");
    repository.write(QStringLiteral("new.txt"), "new\n");
    FakeContext context;
    context.setUrl(QUrl::fromLocalFile(repository.root()));

    Result result = call(QStringLiteral("add"), {{QStringLiteral("files"), QJsonArray{QStringLiteral("other.txt")}}}, &context);
    QVERIFY(!result.error);
    QVERIFY(repository.status().contains(QLatin1String("A  other.txt")));
    QCOMPARE(result.notice, QStringLiteral("Added 1 file to Git."));

    // Exactly these files, also a new one; the staged other.txt stays out.
    result = call(QStringLiteral("commit"),
                  {{QStringLiteral("message"), QStringLiteral("Change a\n\nAnd add new.")},
                   {QStringLiteral("files"), QJsonArray{QStringLiteral("a.txt"), QStringLiteral("new.txt")}}},
                  &context);
    QVERIFY2(!result.error, QJsonDocument(result.value).toJson().constData());
    QVERIFY(!result.value.value(QLatin1String("hash")).toString().isEmpty());
    QVERIFY(result.notice.contains(QLatin1String("Change a")));
    QCOMPARE(repository.git("log -1 --format=%s"), QStringLiteral("Change a"));
    QCOMPARE(repository.git("show --name-only --format= HEAD").split(QLatin1Char('\n')), (QStringList{QStringLiteral("a.txt"), QStringLiteral("new.txt")}));
    QVERIFY(repository.status().contains(QLatin1String("A  other.txt")));

    // No message, no files.
    QVERIFY(call(QStringLiteral("commit"),
                 {{QStringLiteral("message"), QStringLiteral(" ")}, {QStringLiteral("files"), QJsonArray{QStringLiteral("other.txt")}}},
                 &context)
                .error);
    QVERIFY(call(QStringLiteral("commit"), {{QStringLiteral("message"), QStringLiteral("x")}, {QStringLiteral("files"), QJsonArray()}}, &context).error);
}

void GitAiToolsTest::testSetCommitMessage()
{
    TestRepository repository;
    repository.write(QStringLiteral("a.txt"), "one\n");
    repository.commitAll("first");
    repository.write(QStringLiteral("a.txt"), "two\n");
    FakeContext context;
    context.setUrl(QUrl::fromLocalFile(repository.root()));
    CommitDraft *draft = CommitDraft::of(QDir(repository.root()).canonicalPath());
    QSignalSpy messageChanged(draft, &CommitDraft::messageChanged);

    Result result = call(QStringLiteral("set_commit_message"), {{QStringLiteral("message"), QStringLiteral("\nChange a\n\nTwo instead of one.\n")}}, &context);
    QVERIFY2(!result.error, QJsonDocument(result.value).toJson().constData());
    QCOMPARE(draft->message(), QStringLiteral("Change a\n\nTwo instead of one."));
    QCOMPARE(messageChanged.count(), 1);
    QVERIFY(!result.value.value(QLatin1String("replaced")).toBool());
    QVERIFY(result.notice.contains(QLatin1String("Change a")));
    QVERIFY(!result.notice.contains(QLatin1String("Two instead")));
    // Nothing committed, nothing staged.
    QCOMPARE(repository.git("log -1 --format=%s"), QStringLiteral("first"));
    QCOMPARE(repository.status(), QStringLiteral(" M a.txt\n"));

    // What the user wrote is replaced, and the agent learns it.
    draft->setMessage(QStringLiteral("my own words"));
    result = call(QStringLiteral("set_commit_message"), {{QStringLiteral("message"), QStringLiteral("Better words")}}, &context);
    QVERIFY(!result.error);
    QVERIFY(result.value.value(QLatin1String("replaced")).toBool());
    QCOMPARE(draft->message(), QStringLiteral("Better words"));

    // No message.
    QVERIFY(call(QStringLiteral("set_commit_message"), {{QStringLiteral("message"), QStringLiteral("  \n")}}, &context).error);
    QCOMPARE(draft->message(), QStringLiteral("Better words"));
    draft->setMessage(QString());
}

void GitAiToolsTest::testBranches()
{
    TestRepository repository;
    repository.write(QStringLiteral("a.txt"), "one\n");
    repository.commitAll("first");
    FakeContext context;
    context.setUrl(QUrl::fromLocalFile(repository.root()));

    QVERIFY(call(QStringLiteral("create_branch"), {{QStringLiteral("name"), QStringLiteral("bad name")}}, &context).error);
    Result result = call(QStringLiteral("create_branch"), {{QStringLiteral("name"), QStringLiteral("feature")}}, &context);
    QVERIFY2(!result.error, QJsonDocument(result.value).toJson().constData());
    QCOMPARE(repository.git("branch --show-current"), QStringLiteral("feature"));

    result = call(QStringLiteral("branches"), {}, &context);
    QStringList names;
    for (const QJsonValue &branch : result.value.value(QLatin1String("branches")).toArray()) {
        names.append(branch.toObject().value(QLatin1String("name")).toString()
                     + (branch.toObject().value(QLatin1String("current")).toBool() ? QStringLiteral("*") : QString()));
    }
    QVERIFY2(names.contains(QStringLiteral("feature*")) && names.contains(QStringLiteral("main")), qPrintable(names.join(QLatin1Char(' '))));

    result = call(QStringLiteral("switch_branch"), {{QStringLiteral("name"), QStringLiteral("main")}}, &context);
    QVERIFY(!result.error);
    QCOMPARE(repository.git("branch --show-current"), QStringLiteral("main"));
}

void GitAiToolsTest::testPush()
{
    QTemporaryDir dir;
    runGit(
        dir.path(),
        {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), QStringLiteral("remote.git")});
    runGit(dir.path(), {QStringLiteral("clone"), QStringLiteral("-q"), QStringLiteral("remote.git"), QStringLiteral("clone")});
    const QString clone = QFileInfo(dir.path() + QStringLiteral("/clone")).canonicalFilePath();
    QFile file(clone + QStringLiteral("/a.txt"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("a\n");
    file.close();
    runGit(clone, {QStringLiteral("add"), QStringLiteral("a.txt")});
    runGit(clone, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("first")});
    runGit(clone, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("b\n");
    file.close();
    runGit(clone, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-am"), QStringLiteral("second")});

    FakeContext context;
    context.setUrl(QUrl::fromLocalFile(clone));
    Result result = call(QStringLiteral("push"), {}, &context);
    QVERIFY2(!result.error, QJsonDocument(result.value).toJson().constData());
    QCOMPARE(runGit(dir.path() + QStringLiteral("/remote.git"), {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")}),
             QStringLiteral("second"));

    result = call(QStringLiteral("fetch"), {}, &context);
    QVERIFY(!result.error);
}

QTEST_MAIN(GitAiToolsTest)

#include "gitaitoolstest.moc"
