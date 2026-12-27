/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitoperations.h"
#include "giterrordialog.h"
#include "gitjob.h"
#include "gitplugin.h"
#include "gitrepository.h"
#include "gitwindowextension.h"
#include "testrepository.h"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <cerrno>
#include <csignal>

// Fetch, pull and push between throwaway repositories: a bare "remote" and two clones of it.
class GitOperationsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void testFetchAndPull();
    void testPushOfAnUpstreamBranch();
    void testFailedPush();
    void testPullConflict();
    void testErrorExplanations_data();
    void testErrorExplanations();
    void testErrorDialogAsksTheAi();
    void testCancel();
    void testActionsFollowTheView();
    void testPublishBranch_data();
    void testPublishBranch();
    void testPushRemote();
    void testPluginRefreshesItsRepository();
    void testOperationThroughSymlink();

private:
    QString git(const QString &directory, const QStringList &arguments);
    void commitFile(const QString &clone, const QString &name, const QByteArray &content);
    QString path(const QString &name) const;
    QString head(const QString &repository, const QString &revision = QStringLiteral("main"));
    /// Runs the operation and returns its error text, empty on success.
    QString run(GitJob::Operation operation, const QString &clone, QString *message = nullptr);

    std::unique_ptr<QTemporaryDir> m_dir;
};

void GitOperationsTest::initTestCase()
{
    if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty()) {
        QSKIP("git is not installed");
    }
    isolateGit();
}

void GitOperationsTest::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    git(m_dir->path(),
        {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), QStringLiteral("remote.git")});
    git(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), QStringLiteral("remote.git"), QStringLiteral("a")});
    commitFile(QStringLiteral("a"), QStringLiteral("file.txt"), "start\n");
    git(path(QStringLiteral("a")), {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    git(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), QStringLiteral("remote.git"), QStringLiteral("b")});
}

void GitOperationsTest::cleanup()
{
    m_dir.reset();
}

QString GitOperationsTest::path(const QString &name) const
{
    return m_dir->filePath(name);
}

QString GitOperationsTest::git(const QString &directory, const QStringList &arguments)
{
    QProcess process;
    process.setWorkingDirectory(directory);
    process.start(QStringLiteral("git"), arguments);
    if (!process.waitForFinished() || process.exitCode() != 0) {
        qWarning() << arguments << process.readAllStandardError();
        return QString();
    }
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}

void GitOperationsTest::commitFile(const QString &clone, const QString &name, const QByteArray &content)
{
    QFile file(path(clone) + QLatin1Char('/') + name);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
    file.close();
    git(path(clone), {QStringLiteral("add"), name});
    git(path(clone), {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("change")});
}

QString GitOperationsTest::head(const QString &repository, const QString &revision)
{
    return git(path(repository), {QStringLiteral("rev-parse"), revision});
}

QString GitOperationsTest::run(GitJob::Operation operation, const QString &clone, QString *message)
{
    GitJob job(operation, path(clone));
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

void GitOperationsTest::testFetchAndPull()
{
    commitFile(QStringLiteral("a"), QStringLiteral("new.txt"), "new\n");
    git(path(QStringLiteral("a")), {QStringLiteral("push"), QStringLiteral("-q")});
    const QString before = head(QStringLiteral("b"));

    QCOMPARE(run(GitJob::Operation::Fetch, QStringLiteral("b")), QString());
    QCOMPARE(head(QStringLiteral("b")), before); // fetch does not change the branch
    QCOMPARE(head(QStringLiteral("b"), QStringLiteral("origin/main")), head(QStringLiteral("a")));

    QString message;
    QCOMPARE(run(GitJob::Operation::Pull, QStringLiteral("b"), &message), QString());
    QCOMPARE(head(QStringLiteral("b")), head(QStringLiteral("a")));
    QVERIFY(QFile::exists(path(QStringLiteral("b/new.txt"))));
    QCOMPARE(message, QStringLiteral("Pulled the remote changes into b."));

    QCOMPARE(run(GitJob::Operation::Pull, QStringLiteral("b"), &message), QString());
    QCOMPARE(message, QStringLiteral("b is already up to date."));
}

void GitOperationsTest::testPushOfAnUpstreamBranch()
{
    commitFile(QStringLiteral("a"), QStringLiteral("new.txt"), "new\n");
    QVERIFY(!GitRepository(path(QStringLiteral("a"))).pushNeedsUpstream());
    QString message;
    QCOMPARE(run(GitJob::Operation::Push, QStringLiteral("a"), &message), QString());
    QCOMPARE(head(QStringLiteral("remote.git")), head(QStringLiteral("a")));
    QCOMPARE(message, QStringLiteral("Pushed a."));
    QCOMPARE(run(GitJob::Operation::Push, QStringLiteral("a"), &message), QString());
    QCOMPARE(message, QStringLiteral("a has nothing to push."));
}

void GitOperationsTest::testFailedPush()
{
    commitFile(QStringLiteral("a"), QStringLiteral("new.txt"), "new\n");
    git(path(QStringLiteral("a")), {QStringLiteral("push"), QStringLiteral("-q")});
    commitFile(QStringLiteral("b"), QStringLiteral("other.txt"), "other\n");
    const QString remote = head(QStringLiteral("remote.git"));

    // Through GitOperations: the dialog shows git's output, the remote is not overwritten.
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    QVERIFY(GitOperations::instance()->start(GitJob::Operation::Push, path(QStringLiteral("b")), {}, nullptr));
    QVERIFY(GitOperations::instance()->isRunning(path(QStringLiteral("b"))));
    // One job per working tree.
    QVERIFY(!GitOperations::instance()->start(GitJob::Operation::Fetch, path(QStringLiteral("b")), {}, nullptr));
    QVERIFY(changed.wait(20000));
    QVERIFY(!GitOperations::instance()->isRunning(path(QStringLiteral("b"))));
    QCOMPARE(changed.at(0).at(1).toString(), QString());
    QCOMPARE(head(QStringLiteral("remote.git")), remote);

    QDialog *box = nullptr;
    const QWidgetList widgets = QApplication::topLevelWidgets();
    for (QWidget *widget : widgets) {
        if (widget->objectName() == QLatin1String("gitErrorBox")) {
            box = qobject_cast<QDialog *>(widget);
        }
    }
    QVERIFY(box);
    // Git's output as it is, a sentence that says what to do, and the next step as a button.
    const QString output = box->findChild<QPlainTextEdit *>(QStringLiteral("gitErrorOutput"))->toPlainText();
    QVERIFY2(output.contains(QLatin1String("rejected")), qPrintable(output));
    QVERIFY(box->findChild<QLabel *>(QStringLiteral("gitErrorExplanation"))->text().contains(QLatin1String("Pull them first")));
    QVERIFY(box->findChild<QPushButton *>(QStringLiteral("gitErrorPull")));
    QVERIFY(!box->findChild<QPushButton *>(QStringLiteral("gitErrorAskAi"))); // no window with an AI panel
    if (const QString file = qEnvironmentVariable("ORCINUS_GIT_SCREENSHOT"); !file.isEmpty()) {
        box->show();
        QVERIFY(QTest::qWaitForWindowExposed(box));
        QVERIFY(box->grab().save(file));
    }
    delete box;
}

void GitOperationsTest::testPullConflict()
{
    commitFile(QStringLiteral("a"), QStringLiteral("file.txt"), "from a\n");
    git(path(QStringLiteral("a")), {QStringLiteral("push"), QStringLiteral("-q")});
    commitFile(QStringLiteral("b"), QStringLiteral("file.txt"), "from b\n");
    git(path(QStringLiteral("b")), {QStringLiteral("config"), QStringLiteral("pull.rebase"), QStringLiteral("false")});
    // Git reports conflicts on the standard output.
    const QString error = run(GitJob::Operation::Pull, QStringLiteral("b"));
    QVERIFY2(error.contains(QLatin1String("CONFLICT")), qPrintable(error));
    QCOMPARE(GitRepository(path(QStringLiteral("b"))).status().versionOf(QStringLiteral("file.txt"), false), KVersionControlPlugin::ConflictingVersion);
}

void GitOperationsTest::testErrorExplanations_data()
{
    QTest::addColumn<int>("operation");
    QTest::addColumn<QString>("output");
    QTest::addColumn<QString>("expected"); ///< a part of the explanation, empty for none
    QTest::addColumn<bool>("pull");
    using Operation = GitJob::Operation;
    QTest::newRow("push rejected")
        << int(Operation::Push)
        << QStringLiteral(" ! [rejected]        main -> main (fetch first)\nerror: failed to push some refs to 'x'\nhint: Updates were rejected")
        << QStringLiteral("Pull them first") << true;
    QTest::newRow("push not fast-forward") << int(Operation::Push) << QStringLiteral(" ! [rejected]        main -> main (non-fast-forward)")
                                           << QStringLiteral("Pull them first") << true;
    QTest::newRow("local changes") << int(Operation::Pull)
                                   << QStringLiteral(
                                          "error: Your local changes to the following files would be overwritten by merge:\n\tdocs/notes.txt\n\tsrc/"
                                          "app.py\nPlease commit your changes or stash them before you merge.\nAborting")
                                   << QStringLiteral("docs/notes.txt, src/app.py") << false;
    QTest::newRow("untracked in the way")
        << int(Operation::SwitchBranch)
        << QStringLiteral("error: The following untracked working tree files would be overwritten by checkout:\n\tversion.txt\nPlease move or remove them")
        << QStringLiteral("version.txt") << false;
    QTest::newRow("local changes, without tabs") << int(Operation::SwitchBranch)
                                                 << QStringLiteral(
                                                        "error: Your local changes to the following files would be overwritten by checkout:\na.txt\nb "
                                                        "c.txt\nPlease commit your changes or stash them before you switch branches.\nAborting")
                                                 << QStringLiteral("overwritten: a.txt, b c.txt.") << false;
    QTest::newRow("conflict") << int(Operation::Pull)
                              << QStringLiteral("CONFLICT (content): Merge conflict in settings.txt\nAutomatic merge failed; fix conflicts")
                              << QStringLiteral("conflict") << false;
    QTest::newRow("password") << int(Operation::Fetch) << QStringLiteral("fatal: Authentication failed for 'https://x/'") << QStringLiteral("sign in") << false;
    QTest::newRow("password dialog canceled")
        << int(Operation::Fetch)
        << QStringLiteral(
               "error: unable to read askpass response from '/usr/bin/ksshaskpass'\nfatal: could not read Username for 'http://x': terminal prompts disabled")
        << QStringLiteral("was canceled") << false;
    QTest::newRow("ssh key") << int(Operation::Fetch) << QStringLiteral("git@x: Permission denied (publickey).\nfatal: Could not read from remote repository.")
                             << QStringLiteral("SSH key") << false;
    QTest::newRow("network") << int(Operation::Fetch) << QStringLiteral("fatal: unable to access 'https://x/': Could not resolve host: x")
                             << QStringLiteral("cannot be reached") << false;
    QTest::newRow("no repository") << int(Operation::Fetch) << QStringLiteral("fatal: '/nowhere' does not appear to be a git repository")
                                   << QStringLiteral("no repository") << false;
    QTest::newRow("no upstream") << int(Operation::Pull) << QStringLiteral("There is no tracking information for the current branch.")
                                 << QStringLiteral("Push it once") << false;
    QTest::newRow("no remote") << int(Operation::Push) << QStringLiteral("fatal: No configured push destination.") << QStringLiteral("no remote") << false;
    QTest::newRow("unknown") << int(Operation::Fetch) << QStringLiteral("fatal: something new") << QString() << false;
    // A rejected push is only that for a push.
    QTest::newRow("rejected, but not a push") << int(Operation::Fetch) << QStringLiteral(" ! [rejected]        main -> main (non-fast-forward)") << QString()
                                              << false;
}

void GitOperationsTest::testErrorExplanations()
{
    QFETCH(int, operation);
    QFETCH(QString, output);
    QFETCH(QString, expected);
    QFETCH(bool, pull);
    const GitErrorDialog::Explanation explanation = GitErrorDialog::explain(GitJob::Operation(operation), output);
    if (expected.isEmpty()) {
        QVERIFY2(explanation.text.isEmpty(), qPrintable(explanation.text));
    } else {
        QVERIFY2(explanation.text.contains(expected), qPrintable(explanation.text));
    }
    QCOMPARE(explanation.offerPull, pull);
    // Only a switch can put the changes aside and try again.
    QCOMPARE(explanation.offerPutAside,
             operation == int(GitJob::Operation::SwitchBranch)
                 && (output.contains(QLatin1String("would be overwritten")) || output.contains(QLatin1String("untracked working tree files"))));
}

void GitOperationsTest::testErrorDialogAsksTheAi()
{
    QWidget window;
    FakeContext context;
    context.mainWindow = &window;
    GitWindowExtension extension(&context);
    const QString output = QStringLiteral("fatal: something new");
    GitErrorDialog dialog(GitJob::Operation::Fetch, path(QStringLiteral("b")), output, &window);
    QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("gitErrorExplanation"))->isHidden());
    QVERIFY(!dialog.findChild<QPushButton *>(QStringLiteral("gitErrorPull")));
    // Long lines are broken at the edge instead of being scrolled.
    QCOMPARE(dialog.findChild<QPlainTextEdit *>(QStringLiteral("gitErrorOutput"))->lineWrapMode(), QPlainTextEdit::WidgetWidth);
    auto *ask = dialog.findChild<QPushButton *>(QStringLiteral("gitErrorAskAi"));
    QVERIFY(ask);
    ask->click();
    // Only into the input field; askAi() never sends.
    QCOMPARE(context.aiPrompts.size(), 1);
    QVERIFY(context.aiPrompts.constFirst().contains(output));
    QVERIFY(context.aiPrompts.constFirst().contains(path(QStringLiteral("b"))));
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
}

void GitOperationsTest::testCancel()
{
    // An "ssh" that never answers; it writes down its process ID.
    const QString script = path(QStringLiteral("ssh.sh"));
    QFile file(script);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("#!/bin/sh\necho $$ > '" + path(QStringLiteral("pid")).toUtf8() + ".tmp'\nmv '" + path(QStringLiteral("pid")).toUtf8() + ".tmp' '"
               + path(QStringLiteral("pid")).toUtf8() + "'\nexec sleep 60\n");
    file.close();
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    git(path(QStringLiteral("b")), {QStringLiteral("config"), QStringLiteral("core.sshCommand"), script});
    git(path(QStringLiteral("b")), {QStringLiteral("remote"), QStringLiteral("set-url"), QStringLiteral("origin"), QStringLiteral("ssh://invalid.example/x")});

    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    GitJob *job = GitOperations::instance()->start(GitJob::Operation::Fetch, path(QStringLiteral("b")), {}, nullptr);
    QVERIFY(job);
    QTRY_VERIFY(QFile::exists(path(QStringLiteral("pid"))));
    QFile pidFile(path(QStringLiteral("pid")));
    QVERIFY(pidFile.open(QIODevice::ReadOnly));
    const auto pid = static_cast<pid_t>(pidFile.readAll().trimmed().toLongLong());
    QVERIFY(pid > 0);
    QCOMPARE(::kill(pid, 0), 0);

    QElapsedTimer timer;
    timer.start();
    QVERIFY(job->kill());
    QVERIFY(timer.elapsed() < 2500);
    QCOMPARE(changed.size(), 1);
    QVERIFY(!GitOperations::instance()->isRunning(path(QStringLiteral("b"))));
    // Also the helper is gone, not only git.
    QTRY_VERIFY(::kill(pid, 0) == -1 && errno == ESRCH);
    const QWidgetList widgets = QApplication::topLevelWidgets();
    for (QWidget *widget : widgets) {
        QVERIFY(widget->objectName() != QLatin1String("gitErrorBox"));
    }
}

void GitOperationsTest::testActionsFollowTheView()
{
    FakeContext context;
    GitWindowExtension extension(&context);
    QList<QAction *> actions = extension.actions();
    QCOMPARE(actions.size(), 9);
    actions.removeIf([](const QAction *action) {
        return action->isSeparator();
    });
    const auto enabled = [&actions]() {
        return std::all_of(actions.begin(), actions.end(), [](const QAction *action) {
            return action->isEnabled();
        });
    };
    const auto disabled = [&actions]() {
        return std::none_of(actions.begin(), actions.end(), [](const QAction *action) {
            return action->isEnabled();
        });
    };
    QVERIFY(disabled());
    context.setUrl(QUrl::fromLocalFile(path(QStringLiteral("b"))));
    QVERIFY(enabled());
    context.setUrl(QUrl(QStringLiteral("trash:/")));
    QVERIFY(disabled());
    QDir().mkpath(path(QStringLiteral("b/sub")));
    context.setUrl(QUrl::fromLocalFile(path(QStringLiteral("b/sub"))));
    QVERIFY(enabled());

    // Disabled while a job runs.
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    QAction *fetch = actions.at(1);
    const auto overview = std::find_if(actions.begin(), actions.end(), [](const QAction *action) {
        return action->objectName() == QLatin1String("overview");
    });
    QVERIFY(overview != actions.end());
    const QAction *const overviewAction = *overview;
    actions.erase(overview);
    const auto log = std::find_if(actions.begin(), actions.end(), [](const QAction *action) {
        return action->objectName() == QLatin1String("log");
    });
    QVERIFY(log != actions.end());
    const QAction *const logAction = *log;
    actions.erase(log);
    fetch->trigger();
    QVERIFY(disabled());
    QVERIFY(overviewAction->isEnabled()); // they only look
    QVERIFY(logAction->isEnabled());
    QVERIFY(changed.wait(20000));
    QCOMPARE(changed.at(0).at(1).toString(), QStringLiteral("Fetched the remote changes of b."));
    QVERIFY(enabled());
}

void GitOperationsTest::testPublishBranch_data()
{
    QTest::addColumn<bool>("publish");
    QTest::newRow("publish") << true;
    QTest::newRow("cancel") << false;
}

void GitOperationsTest::testPublishBranch()
{
    QFETCH(bool, publish);
    git(path(QStringLiteral("b")), {QStringLiteral("switch"), QStringLiteral("-q"), QStringLiteral("-c"), QStringLiteral("topic")});
    commitFile(QStringLiteral("b"), QStringLiteral("topic.txt"), "topic\n");
    QVERIFY(GitRepository(path(QStringLiteral("b"))).pushNeedsUpstream());

    FakeContext context;
    GitWindowExtension extension(&context);
    context.setUrl(QUrl::fromLocalFile(path(QStringLiteral("b"))));
    bool asked = false;
    QTimer::singleShot(0, this, [&asked, publish]() {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            asked = true;
            if (publish) {
                box->defaultButton()->click();
            } else {
                box->button(QMessageBox::Cancel)->click();
            }
        }
    });
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    extension.actions().at(3)->trigger();
    QVERIFY(asked);
    if (publish) {
        QVERIFY(changed.wait(20000));
        QCOMPARE(head(QStringLiteral("remote.git"), QStringLiteral("topic")), head(QStringLiteral("b"), QStringLiteral("topic")));
        QVERIFY(!GitRepository(path(QStringLiteral("b"))).pushNeedsUpstream());
    } else {
        QVERIFY(!GitOperations::instance()->isRunning(path(QStringLiteral("b"))));
        QCOMPARE(git(path(QStringLiteral("remote.git")), {QStringLiteral("branch"), QStringLiteral("--list"), QStringLiteral("topic")}), QString());
    }
}

void GitOperationsTest::testPushRemote()
{
    const QString b = path(QStringLiteral("b"));
    QCOMPARE(GitRepository(b).defaultPushRemote(), QStringLiteral("origin"));
    git(b, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("mine"), path(QStringLiteral("a"))});
    git(b, {QStringLiteral("switch"), QStringLiteral("-q"), QStringLiteral("-c"), QStringLiteral("topic")});
    QCOMPARE(GitRepository(b).defaultPushRemote(), QStringLiteral("origin"));
    git(b, {QStringLiteral("config"), QStringLiteral("remote.pushDefault"), QStringLiteral("mine")});
    QCOMPARE(GitRepository(b).defaultPushRemote(), QStringLiteral("mine"));
    git(b, {QStringLiteral("config"), QStringLiteral("--unset"), QStringLiteral("remote.pushDefault")});
    git(b, {QStringLiteral("remote"), QStringLiteral("rename"), QStringLiteral("origin"), QStringLiteral("theirs")});
    QCOMPARE(GitRepository(b).defaultPushRemote(), QString()); // two, none of them the default

    QVERIFY(GitRepository(b).pushNeedsUpstream());
    git(b, {QStringLiteral("config"), QStringLiteral("push.autoSetupRemote"), QStringLiteral("true")});
    QVERIFY(!GitRepository(b).pushNeedsUpstream());
}

void GitOperationsTest::testPluginRefreshesItsRepository()
{
    GitPlugin shown;
    GitPlugin other;
    QVERIFY(shown.beginRetrieval(path(QStringLiteral("b"))));
    shown.endRetrieval();
    QVERIFY(other.beginRetrieval(path(QStringLiteral("a"))));
    other.endRetrieval();
    QSignalSpy shownChanged(&shown, &KVersionControlPlugin::itemVersionsChanged);
    QSignalSpy shownMessage(&shown, &KVersionControlPlugin::operationCompletedMessage);
    QSignalSpy otherChanged(&other, &KVersionControlPlugin::itemVersionsChanged);
    QVERIFY(GitOperations::instance()->start(GitJob::Operation::Pull, path(QStringLiteral("b")), {}, nullptr));
    QVERIFY(shownChanged.wait(20000));
    QCOMPARE(shownMessage.size(), 1);
    QCOMPARE(otherChanged.size(), 0);
}

void GitOperationsTest::testOperationThroughSymlink()
{
    // One window shows the repository through a link, another one directly: the same repository.
    const QString link = path(QStringLiteral("link"));
    QVERIFY(QFile::link(path(QStringLiteral("b")), link));
    FakeContext linkedContext;
    GitWindowExtension linkedExtension(&linkedContext);
    linkedContext.setUrl(QUrl::fromLocalFile(link));
    FakeContext directContext;
    GitWindowExtension directExtension(&directContext);
    directContext.setUrl(QUrl::fromLocalFile(path(QStringLiteral("b"))));
    GitPlugin plugin;
    QVERIFY(plugin.beginRetrieval(link));
    plugin.endRetrieval();

    QSignalSpy pluginChanged(&plugin, &KVersionControlPlugin::itemVersionsChanged);
    linkedExtension.actions().at(1)->trigger();
    QVERIFY(!linkedExtension.actions().at(0)->isEnabled());
    QVERIFY(!directExtension.actions().at(0)->isEnabled());
    QVERIFY(pluginChanged.wait(20000));
}

QTEST_MAIN(GitOperationsTest)

#include "gitoperationstest.moc"
