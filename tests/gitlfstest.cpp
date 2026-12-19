/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "commitdialog.h"
#include "commitdraft.h"
#include "newfileactions.h"
#include "testrepository.h"

#include <KMessageWidget>

#include <QAction>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QTest>
#include <QTimer>

using LfsState = GitRepository::LfsState;

/// With a stand-in for git-lfs, so it does not have to be installed; one test uses the real one.
class GitLfsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void testState();
    void testCommitIsBlocked();
    void testNotInstalled();
    void testCommitChecksAgain();
    void testOtherFilesAreNotBlocked();
    void testForeignHook();
    void testAdd();
    void testAddFolder();
    void testAddOffersSetUp();
    void testStagedInFullSize();
    void testMergeWithFileInFullSize();
    void testStagedPartInFullSize();
    void testRealGitLfs();

private:
    QString commit(CommitDialog *dialog);
    bool isPointer(const char *object) const;
    void setUp() const;

    QByteArray m_originalPath;
    QTemporaryDir m_programs;
    std::unique_ptr<TestRepository> m_repo;
    const QByteArray m_picture = QByteArray(5000, 'x');
    const QString m_name = QStringLiteral("hero.psd");
};

void GitLfsTest::initTestCase()
{
    isolateGit();
    m_originalPath = qgetenv("PATH");
    QFile program(m_programs.filePath(QStringLiteral("git-lfs")));
    QVERIFY(program.open(QIODevice::WriteOnly));
    program.write(R"sh(#!/bin/sh
case "$1" in
install)
    git config --local filter.lfs.clean "git-lfs clean -- %f"
    git config --local filter.lfs.required true
    if [ -e .git/hooks/pre-push ]; then echo "Hook already exists: pre-push"; exit 2; fi
    ;;
clean)
    printf 'version https://git-lfs.github.com/spec/v1\noid sha256:%s\n' "$(sha256sum | cut -d' ' -f1)"
    ;;
esac
)sh");
    program.close();
    QVERIFY(program.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
}

void GitLfsTest::init()
{
    qputenv("PATH", QByteArray(m_programs.path().toUtf8() + ':' + m_originalPath));
    m_repo = std::make_unique<TestRepository>();
    m_repo->write(QStringLiteral(".gitattributes"), "*.psd filter=lfs diff=lfs merge=lfs -text\n");
    m_repo->write(QStringLiteral("a.txt"), "a\n");
    m_repo->commitAll("start");
}

QString GitLfsTest::commit(CommitDialog *dialog)
{
    dialog->draft()->setMessage(QStringLiteral("Message"));
    if (!dialog->draft()->canCommit()) {
        return QStringLiteral("not possible");
    }
    dialog->accept();
    const bool ended = QTest::qWaitFor(
        [dialog]() {
            return dialog->result() == QDialog::Accepted || (!dialog->draft()->isCommitting() && !dialog->draft()->problem().isEmpty());
        },
        20000);
    return ended ? dialog->draft()->problem() : QStringLiteral("timeout");
}

bool GitLfsTest::isPointer(const char *object) const
{
    return m_repo->git(QByteArray(QByteArrayLiteral("cat-file blob ") + object).constData()).startsWith(QLatin1String("version https://git-lfs"));
}

void GitLfsTest::setUp() const
{
    QCOMPARE(GitRepository(m_repo->root()).setUpLfs(), QString());
}

void GitLfsTest::testState()
{
    const GitRepository repository(m_repo->root());
    QCOMPARE(repository.lfsState(), LfsState::NotSetUp);
    const QStringList names{m_name, QStringLiteral("a.txt"), QStringLiteral("new\nline.psd"), QStringLiteral(":ü*.psd")};
    QCOMPARE(repository.lfsFiles(names).paths, QStringList({names.at(0), names.at(2), names.at(3)}));
    QCOMPARE(repository.lfsFiles({QStringLiteral("a.txt")}).state, LfsState::Working); // nothing to do
    setUp();
    QCOMPARE(repository.lfsState(), LfsState::Working);
    m_repo->git("config filter.lfs.process git-lfs-missing");
    QCOMPARE(repository.lfsState(), LfsState::NotInstalled);
}

void GitLfsTest::testCommitIsBlocked()
{
    m_repo->write(m_name, m_picture);
    CommitDialog dialog(m_repo->root());
    auto *bar = dialog.findChild<KMessageWidget *>(QStringLiteral("gitCommitLfs"));
    dialog.draft()->setMessage(QStringLiteral("Message"));
    QVERIFY(bar->isHidden()); // the new file is not checked
    dialog.draft()->setCheckState(m_name, Qt::Checked);
    QVERIFY(!bar->isHidden());
    QVERIFY2(bar->text().contains(m_name) && bar->text().contains(QLatin1String("not set up")), qPrintable(bar->text()));
    QVERIFY(!dialog.draft()->canCommit());

    QCOMPARE(bar->actions().size(), 1);
    bar->actions().constFirst()->trigger();
    QVERIFY(bar->isHidden());
    QCOMPARE(dialog.draft()->checkState(m_name), Qt::Checked);
    QCOMPARE(commit(&dialog), QString());
    QVERIFY(isPointer("HEAD:hero.psd"));
    QCOMPARE(m_repo->read(m_name), m_picture);
    QCOMPARE(m_repo->status(), QString());
}

void GitLfsTest::testNotInstalled()
{
    m_repo->git("config filter.lfs.clean git-lfs-missing");
    m_repo->write(m_name, m_picture);
    CommitDialog dialog(m_repo->root());
    dialog.draft()->setMessage(QStringLiteral("Message"));
    dialog.draft()->setCheckState(m_name, Qt::Checked);
    auto *bar = dialog.findChild<KMessageWidget *>(QStringLiteral("gitCommitLfs"));
    QVERIFY(!bar->isHidden());
    QVERIFY2(bar->text().contains(QLatin1String("package")), qPrintable(bar->text()));
    QVERIFY(bar->actions().isEmpty()); // setting it up does not help
    QVERIFY(!dialog.draft()->canCommit());
}

void GitLfsTest::testCommitChecksAgain()
{
    // What the window has read may be outdated.
    m_repo->write(m_name, m_picture);
    GitRepository::CommitRequest request;
    request.message = QStringLiteral("Message");
    request.paths = {m_name};
    request.newFiles = {m_name};
    const GitRepository repository(m_repo->root());
    QVERIFY(repository.commit(request).contains(QLatin1String("not set up")));
    QCOMPARE(m_repo->status(), QStringLiteral("?? hero.psd\n"));

    // Staged in a terminal, and the whole index is committed.
    m_repo->git("add hero.psd");
    request.wholeIndex = true;
    request.paths.clear();
    request.newFiles.clear();
    QVERIFY(repository.commit(request).contains(QLatin1String("not set up")));
    QCOMPARE(m_repo->status(), QStringLiteral("A  hero.psd\n"));
}

void GitLfsTest::testOtherFilesAreNotBlocked()
{
    m_repo->write(m_name, m_picture);
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    CommitDialog dialog(m_repo->root());
    QCOMPARE(commit(&dialog), QString());
    QCOMPARE(m_repo->status(), QStringLiteral("?? hero.psd\n"));
    // Deleting one needs no Git LFS.
    setUp();
    m_repo->commitAll("picture");
    m_repo->git("config --remove-section filter.lfs");
    QVERIFY(QFile::remove(m_repo->path(m_name)));
    CommitDialog second(m_repo->root());
    QCOMPARE(second.draft()->checkedPaths(), QStringList{m_name});
    QCOMPARE(commit(&second), QString());
    QCOMPARE(m_repo->status(), QString());
}

void GitLfsTest::testForeignHook()
{
    const QByteArray hook = "#!/bin/sh\nexit 0\n";
    m_repo->write(QStringLiteral(".git/hooks/pre-push"), hook);
    m_repo->write(m_name, m_picture);
    CommitDialog dialog(m_repo->root());
    dialog.draft()->setCheckState(m_name, Qt::Checked);
    dialog.draft()->setUpLfs();
    QVERIFY2(dialog.draft()->problem().contains(QLatin1String("pre-push")), qPrintable(dialog.draft()->problem()));
    QCOMPARE(dialog.draft()->lfsProblem(), QString());
    QCOMPARE(m_repo->read(QStringLiteral(".git/hooks/pre-push")), hook);
}

void GitLfsTest::testAdd()
{
    m_repo->write(m_name, m_picture);
    const GitRepository repository(m_repo->root());
    QVERIFY(repository.add({m_name}).contains(QLatin1String("not set up")));
    QCOMPARE(m_repo->status(), QStringLiteral("?? hero.psd\n"));
    setUp();
    QCOMPARE(repository.add({m_name}), QString());
    QVERIFY(isPointer(":hero.psd"));
}

void GitLfsTest::testAddFolder()
{
    m_repo->write(QStringLiteral("art/deep/x.psd"), m_picture);
    m_repo->write(QStringLiteral("text/x.txt"), "x\n");
    const GitRepository repository(m_repo->root());
    for (const QString &folder : {QStringLiteral("art"), QStringLiteral("art/")}) {
        QVERIFY(repository.add({folder}).contains(QLatin1String("x.psd")));
    }
    QCOMPARE(repository.add({QStringLiteral("text/")}), QString());
    // What is ignored is not added, so it does not matter.
    m_repo->write(QStringLiteral(".gitignore"), "*.psd\n");
    m_repo->write(QStringLiteral("art/readme.txt"), "x\n");
    QCOMPARE(repository.add({QStringLiteral("art/")}), QString());
}

void GitLfsTest::testAddOffersSetUp()
{
    m_repo->write(m_name, m_picture);
    NewFileActions actions;
    const QList<QAction *> offered = actions.actionsFor(m_repo->root(), {m_name});
    QCOMPARE(offered.constFirst()->objectName(), QStringLiteral("gitAdd"));
    bool asked = false;
    QTimer timer;
    connect(&timer, &QTimer::timeout, this, [&]() {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            timer.stop();
            asked = true;
            const QList<QAbstractButton *> buttons = box->buttons();
            for (QAbstractButton *button : buttons) {
                if (box->buttonRole(button) == QMessageBox::AcceptRole) {
                    button->click();
                    return;
                }
            }
            box->reject();
        }
    });
    timer.start(20);
    offered.constFirst()->trigger();
    QTRY_VERIFY(asked);
    QTRY_COMPARE(m_repo->status(), QStringLiteral("A  hero.psd\n"));
    QVERIFY(isPointer(":hero.psd"));
}

void GitLfsTest::testStagedInFullSize()
{
    m_repo->write(m_name, m_picture);
    m_repo->git("add hero.psd");
    QVERIFY(!isPointer(":hero.psd"));
    setUp();
    CommitDialog dialog(m_repo->root());
    QCOMPARE(commit(&dialog), QString());
    QVERIFY(isPointer("HEAD:hero.psd"));
    QVERIFY(isPointer(":hero.psd"));
    QCOMPARE(m_repo->status(), QString());
}

void GitLfsTest::testMergeWithFileInFullSize()
{
    m_repo->git("switch -q -c topic");
    m_repo->write(QStringLiteral("b.txt"), "b\n");
    m_repo->commitAll("topic");
    m_repo->git("switch -q main");
    m_repo->write(QStringLiteral("a.txt"), "main\n");
    m_repo->commitAll("main");
    m_repo->git("merge -q --no-commit topic");
    m_repo->write(m_name, m_picture);
    m_repo->git("add hero.psd");
    setUp();
    CommitDialog dialog(m_repo->root());
    QCOMPARE(commit(&dialog), QString());
    QVERIFY(isPointer("HEAD:hero.psd"));
    QCOMPARE(m_repo->git("rev-list --parents -1 HEAD").split(QLatin1Char(' ')).size(), 3);
}

void GitLfsTest::testStagedPartInFullSize()
{
    setUp();
    m_repo->write(m_name, m_picture);
    m_repo->commitAll("picture");
    m_repo->git("config --remove-section filter.lfs");
    m_repo->write(m_name, m_picture + "staged");
    m_repo->git("add hero.psd");
    setUp();
    m_repo->write(m_name, m_picture + "later, and longer");
    CommitDialog dialog(m_repo->root());
    QCOMPARE(dialog.draft()->checkState(m_name), Qt::PartiallyChecked);
    QVERIFY(commit(&dialog).contains(QLatin1String("Check the whole file")));
    dialog.draft()->setCheckState(m_name, Qt::Checked);
    QCOMPARE(commit(&dialog), QString());
    QVERIFY(isPointer("HEAD:hero.psd"));
    QCOMPARE(m_repo->status(), QString());
}

void GitLfsTest::testRealGitLfs()
{
    qputenv("PATH", m_originalPath);
    if (QStandardPaths::findExecutable(QStringLiteral("git-lfs")).isEmpty()) {
        QSKIP("git-lfs is not installed");
    }
    m_repo->write(m_name, m_picture);
    CommitDialog dialog(m_repo->root());
    dialog.draft()->setCheckState(m_name, Qt::Checked);
    QVERIFY(dialog.draft()->canSetUpLfs());
    dialog.draft()->setUpLfs();
    QCOMPARE(dialog.draft()->problem(), QString());
    QCOMPARE(commit(&dialog), QString());
    QVERIFY(isPointer("HEAD:hero.psd"));
    QVERIFY(m_repo->read(QStringLiteral(".git/hooks/pre-push")).contains("git lfs pre-push"));
    QCOMPARE(m_repo->status(), QString());
}

QTEST_MAIN(GitLfsTest)

#include "gitlfstest.moc"
