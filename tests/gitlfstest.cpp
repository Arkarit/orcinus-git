/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "commitdialog.h"
#include "commitdraft.h"
#include "gitfilelist.h"
#include "gitoperations.h"
#include "gitpanel.h"
#include "gitpush.h"
#include "gitsettings.h"
#include "lfsactions.h"
#include "lfslocks.h"
#include "lfslockswindow.h"
#include "newfileactions.h"
#include "testrepository.h"

#include <KMessageWidget>

#include <QAction>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>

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
    void testHook();
    void testPush_data();
    void testPush();
    void testDiff();
    void testDiffWithChangedRule();
    void testLineCounts();
    void testLargeFile();
    void testLargeFileWithoutType();
    void testLargeFileLimit();
    void testStoreTypeMenu();
    void testRulesNotCommitted();
    void testProgress();
    void testMissingFiles();
    void testRealGitLfs();
    void testLocks();
    void testLocksOffline();
    void testLockMenu();
    void testLocksWindow();
    void testRealDownload();
    void testRealLocks();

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
    git config --local filter.lfs.smudge "git-lfs smudge -- %f"
    git config --local filter.lfs.required true
    if [ -e .git/hooks/pre-push ]; then echo "Hook already exists: pre-push"; exit 2; fi
    ;;
locks)
    # As the real one: the cache is only written without --json, and only then there are errors.
    case "$*" in
    *--cached*) cat .git/lfs-cache 2>/dev/null || echo '{"ours":[],"theirs":[]}';;
    *--json*) echo '{"ours":[],"theirs":[]}';;
    *) [ -e .git/offline ] && { echo "connection refused" >&2; exit 2; }; cp .git/lfs-server .git/lfs-cache;;
    esac
    ;;
lock|unlock)
    echo "$*" >> .git/lfs-calls
    if [ "$1" = unlock ] && [ -e .git/changed ] && [ "$2" != --force ]; then echo "Cannot unlock file with uncommitted changes" >&2; exit 2; fi
    ;;
pull)
    [ "$GIT_LFS_FORCE_PROGRESS" = 1 ] || exit 3
    printf 'Downloading LFS objects:  50%% (1/2), 12 MB | 3.4 MB/s      \rDownloading LFS objects: 100%% (2/2), 24 MB | 3.4 MB/s, done.\n'
    echo "something else"
    exit "${FAKE_EXIT:-0}"
    ;;
track)
    [ "$2" = --filename ] && shift
    echo "$2 filter=lfs diff=lfs merge=lfs -text" >> .gitattributes
    ;;
smudge)
    # The content of all test files is "xxx…".
    head -c "$(sed -n 's/^size //p')" /dev/zero | tr '\0' x
    ;;
clean)
    tmp=$(mktemp); cat > "$tmp"
    if head -c 40 "$tmp" | grep -q '^version https://git-lfs'; then cat "$tmp"; else
        printf 'version https://git-lfs.github.com/spec/v1\noid sha256:%s\nsize %s\n' "$(sha256sum < "$tmp" | cut -d' ' -f1)" "$(stat -c %s "$tmp")"
    fi
    rm "$tmp"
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
    QCOMPARE(dialog.draft()->problem(), QString());
    QCOMPARE(dialog.draft()->lfsProblem(), QString());
    // A note, which does not block.
    auto *bar = dialog.findChild<KMessageWidget *>(QStringLiteral("gitCommitLfs"));
    QVERIFY(!bar->isHidden());
    QVERIFY2(bar->text().contains(QLatin1String("pre-push")), qPrintable(bar->text()));
    QVERIFY(bar->actions().isEmpty());
    dialog.draft()->setCheckState(m_name, Qt::Unchecked);
    QVERIFY(bar->isHidden());
    dialog.draft()->setCheckState(m_name, Qt::Checked);
    QCOMPARE(commit(&dialog), QString());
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

void GitLfsTest::testHook()
{
    using LfsHook = GitRepository::LfsHook;
    const GitRepository repository(m_repo->root());
    const auto writeHook = [this](const QString &name, const QByteArray &content, bool executable = true) {
        m_repo->write(name, content);
        QFile::setPermissions(m_repo->path(name), QFile::ReadOwner | QFile::WriteOwner | (executable ? QFile::ExeOwner : QFile::Permissions()));
    };
    const QString name = QStringLiteral(".git/hooks/pre-push");
    QCOMPARE(repository.lfsHook(), LfsHook::Missing);
    writeHook(name, "#!/bin/sh\n./check\n# git lfs pre-push\n");
    QCOMPARE(repository.lfsHook(), LfsHook::Foreign);
    writeHook(name, "#!/bin/sh\n./check\ngit lfs pre-push \"$@\"\n");
    QCOMPARE(repository.lfsHook(), LfsHook::Working);
    writeHook(name, "#!/bin/sh\ngit lfs pre-push \"$@\"\n", false); // git does not run it
    QCOMPARE(repository.lfsHook(), LfsHook::Foreign);
    m_repo->git("config core.hooksPath my-hooks");
    QCOMPARE(repository.lfsHook(), LfsHook::Missing);
    writeHook(QStringLiteral("my-hooks/pre-push"), "#!/bin/sh\n");
    QCOMPARE(repository.lfsHook(), LfsHook::Foreign);
    QVERIFY(repository.foreignHookText().contains(m_repo->path(QStringLiteral("my-hooks/pre-push"))));
}

void GitLfsTest::testPush_data()
{
    QTest::addColumn<bool>("lfsFile");
    QTest::addColumn<QString>("button"); // empty: no question
    QTest::newRow("no LFS file") << false << QString();
    QTest::newRow("cancel") << true << QStringLiteral("Cancel");
    QTest::newRow("push anyway") << true << QStringLiteral("Push Anyway");
}

void GitLfsTest::testPush()
{
    QFETCH(bool, lfsFile);
    QFETCH(QString, button);
    setUp();
    const QTemporaryDir remote;
    m_repo->git(QByteArray("init -q --bare " + remote.path().toUtf8()).constData());
    m_repo->git(QByteArray("remote add origin " + remote.path().toUtf8()).constData());
    m_repo->git("push -q -u origin main");
    m_repo->write(lfsFile ? m_name : QStringLiteral("b.txt"), m_picture);
    m_repo->commitAll("second");
    m_repo->write(QStringLiteral(".git/hooks/pre-push"), "#!/bin/sh\nexit 0\n");
    QFile::setPermissions(m_repo->path(QStringLiteral(".git/hooks/pre-push")), QFile::ReadOwner | QFile::ExeOwner);

    QString asked;
    QTimer::singleShot(0, this, [&]() {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box) {
            return;
        }
        asked = box->text();
        QCOMPARE(box->defaultButton(), box->button(QMessageBox::Cancel));
        const QList<QAbstractButton *> buttons = box->buttons();
        for (QAbstractButton *candidate : buttons) {
            if (candidate->text().remove(QLatin1Char('&')) == button) {
                candidate->click();
                return;
            }
        }
        box->reject();
    });
    startPush(m_repo->root(), nullptr);
    QCOMPARE(asked.contains(QLatin1String("pre-push")), !button.isEmpty());
    const bool pushed = button != QLatin1String("Cancel");
    QCOMPARE(GitOperations::instance()->isRunning(m_repo->root()), pushed);
    QTRY_VERIFY(!GitOperations::instance()->isRunning(m_repo->root()));
    QCOMPARE(m_repo->git("rev-parse origin/main") == m_repo->git("rev-parse main"), pushed);
}

void GitLfsTest::testDiff()
{
    using DiffOf = GitRepository::DiffOf;
    const GitRepository repository(m_repo->root());
    const auto size = [](qint64 bytes) {
        return QLocale().formattedDataSize(bytes);
    };
    const auto diff = [&](DiffOf of = DiffOf::WorkingTree) {
        const QList<GitStatus::Entry> entries = repository.changes().sortedEntries();
        return entries.isEmpty() ? QString() : repository.diff(entries.constFirst(), of);
    };
    setUp();
    m_repo->write(m_name, m_picture);
    QCOMPARE(diff(), QStringLiteral("hero.psd\nNew binary file in Git LFS, %1\n").arg(size(5000)));
    m_repo->commitAll("picture");
    m_repo->write(m_name, m_picture + m_picture);
    m_repo->git("add hero.psd");
    m_repo->write(m_name, m_picture + m_picture + m_picture);
    QCOMPARE(diff(), QStringLiteral("hero.psd\nBinary file in Git LFS, %1 → %2\n").arg(size(5000), size(15000)));
    QCOMPARE(diff(DiffOf::Staged), QStringLiteral("hero.psd\nBinary file in Git LFS, %1 → %2\n").arg(size(5000), size(10000)));
    m_repo->git("reset -q --hard");
    m_repo->write(m_name, m_picture);
    m_repo->git("mv hero.psd villain.psd");
    QCOMPARE(diff(), QStringLiteral("villain.psd\nBinary file in Git LFS, %1 → %1\n").arg(size(5000)));
    m_repo->git("mv villain.psd hero.psd");
    QVERIFY(QFile::remove(m_repo->path(m_name)));
    QCOMPARE(diff(), QStringLiteral("hero.psd\nDeleted binary file in Git LFS, %1\n").arg(size(5000)));
    // Only a pointer on the disk.
    m_repo->write(m_name, "version https://git-lfs.github.com/spec/v1\noid sha256:0\nsize 7000\n");
    QVERIFY2(diff().contains(QStringLiteral("%1 → %2").arg(size(5000), size(7000))) && diff().contains(QLatin1String("not downloaded")), qPrintable(diff()));
    // Other files as always.
    m_repo->git("reset -q --hard");
    m_repo->write(m_name, m_picture);
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    QVERIFY(diff().contains(QLatin1String("+changed")));
}

void GitLfsTest::testDiffWithChangedRule()
{
    const GitRepository repository(m_repo->root());
    // Stored in git itself until now.
    m_repo->write(QStringLiteral("b.bin"), m_picture);
    m_repo->commitAll("without-LFS");
    setUp();
    m_repo->write(QStringLiteral(".gitattributes"), "*.bin filter=lfs diff=lfs merge=lfs -text\n");
    m_repo->write(QStringLiteral("b.bin"), m_picture + m_picture);
    GitStatus::Entry entry;
    entry.path = QStringLiteral("b.bin");
    QVERIFY(repository.diff(entry, GitRepository::DiffOf::WorkingTree).contains(QLatin1String("history keeps")));
    m_repo->commitAll("with-LFS");
    m_repo->write(QStringLiteral(".gitattributes"), "\n");
    QVERIFY(repository.diff(entry, GitRepository::DiffOf::WorkingTree).contains(QLatin1String("no rule")));
}

void GitLfsTest::testLineCounts()
{
    setUp();
    m_repo->write(m_name, m_picture);
    m_repo->commitAll("picture");
    m_repo->write(m_name, m_picture + m_picture);
    m_repo->write(QStringLiteral("a.txt"), "a\nb\n");
    const auto counts = GitRepository(m_repo->root()).lineCounts();
    QCOMPARE(counts.keys(), QStringList{QStringLiteral("a.txt")});
    QCOMPARE(counts.value(QStringLiteral("a.txt")).added, 1);
}

void GitLfsTest::testLargeFile()
{
    const QByteArray large(3 * 1024 * 1024, 'x');
    GitSettings::instance()->setLargeFileSize(2);
    m_repo->git("rm -q .gitattributes");
    m_repo->commitAll("no-rules");
    m_repo->write(QStringLiteral("old.bin"), m_picture);
    m_repo->commitAll("old");
    m_repo->write(QStringLiteral("small.bin"), QByteArray(1024 * 1024, 'x'));
    m_repo->write(QStringLiteral("big.bin"), large);
    m_repo->write(QStringLiteral("bigger.bin"), large + large);
    m_repo->git("add bigger.bin"); // already staged in full size
    CommitDialog dialog(m_repo->root());
    auto *bar = dialog.findChild<KMessageWidget *>(QStringLiteral("gitCommitLfs"));
    dialog.draft()->setMessage(QStringLiteral("Message"));
    dialog.draft()->setCheckState(QStringLiteral("small.bin"), Qt::Checked);
    dialog.draft()->setCheckState(QStringLiteral("bigger.bin"), Qt::Unchecked);
    QVERIFY(bar->isHidden());
    dialog.draft()->setCheckState(QStringLiteral("big.bin"), Qt::Checked);
    dialog.draft()->setCheckState(QStringLiteral("bigger.bin"), Qt::Checked);
    QVERIFY(!bar->isHidden());
    QVERIFY2(bar->text().contains(QStringLiteral("“bigger.bin”")) && bar->text().contains(QLatin1String("1 more file")), qPrintable(bar->text()));
    QVERIFY(dialog.draft()->canCommit()); // only a warning
    QCOMPARE(bar->actions().size(), 1);
    QCOMPARE(bar->actions().constFirst()->text(), QStringLiteral("Store All *.bin in Git LFS"));

    bar->actions().constFirst()->trigger(); // also sets Git LFS up
    QVERIFY2(bar->isHidden(), qPrintable(bar->text()));
    QCOMPARE(dialog.draft()->problem(), QString());
    QCOMPARE(dialog.draft()->checkState(QStringLiteral(".gitattributes")), Qt::Checked);
    QCOMPARE(dialog.draft()->checkState(QStringLiteral("big.bin")), Qt::Checked);
    QCOMPARE(commit(&dialog), QString());
    QVERIFY(isPointer("HEAD:big.bin"));
    QVERIFY(isPointer("HEAD:bigger.bin"));
    QVERIFY(isPointer(":bigger.bin"));
    QCOMPARE(m_repo->git("cat-file -p HEAD:.gitattributes"), QStringLiteral("*.bin filter=lfs diff=lfs merge=lfs -text"));
    GitSettings::instance()->setLargeFileSize(GitSettings::DefaultLargeFileSize);
}

void GitLfsTest::testLargeFileWithoutType()
{
    GitSettings::instance()->setLargeFileSize(2);
    m_repo->write(QStringLiteral("data/level"), QByteArray(3 * 1024 * 1024, 'x'));
    CommitDialog dialog(m_repo->root());
    dialog.draft()->setCheckState(QStringLiteral("data/level"), Qt::Checked);
    auto *bar = dialog.findChild<KMessageWidget *>(QStringLiteral("gitCommitLfs"));
    QCOMPARE(bar->actions().value(0)->text(), QStringLiteral("Store in Git LFS"));
    bar->actions().constFirst()->trigger();
    QVERIFY(bar->isHidden());
    QVERIFY(m_repo->read(QStringLiteral(".gitattributes")).contains("\ndata/level filter=lfs"));
    GitSettings::instance()->setLargeFileSize(GitSettings::DefaultLargeFileSize);
}

void GitLfsTest::testLargeFileLimit()
{
    m_repo->write(QStringLiteral("a.txt"), QByteArray(3 * 1024 * 1024, 'x'));
    CommitDialog dialog(m_repo->root());
    QCOMPARE(dialog.draft()->largeFile(), QString()); // 50 MiB
    GitSettings::instance()->setLargeFileSize(3);
    QCOMPARE(dialog.draft()->largeFile(), QStringLiteral("a.txt"));
    QVERIFY(!dialog.findChild<KMessageWidget *>(QStringLiteral("gitCommitLfs"))->isHidden()); // the open window follows
    GitSettings::instance()->setLargeFileSize(0);
    QCOMPARE(dialog.draft()->largeFile(), QString());
    GitSettings::instance()->setLargeFileSize(GitSettings::DefaultLargeFileSize);
}

void GitLfsTest::testStoreTypeMenu()
{
    const QByteArray binary("\0\1\2", 3);
    m_repo->git("rm -q .gitattributes");
    m_repo->commitAll("no-rules");
    for (const char *name : {"new.bin", "dir/new2.bin", "new.dat", "new.txt", "noextension"}) {
        m_repo->write(QLatin1String(name), QByteArray(name).endsWith("txt") ? QByteArray("text") : binary);
    }
    m_repo->write(QStringLiteral("old.bin"), binary);
    m_repo->git("add old.bin");
    m_repo->git("commit -q -m old");
    LfsActions actions;
    const auto texts = [&](const QStringList &newFiles, const QStringList &versioned = {}) {
        QStringList result;
        const QList<QAction *> offered = actions.actionsFor(m_repo->root(), newFiles, versioned);
        for (const QAction *action : offered) {
            result.append(action->text());
        }
        return result;
    };
    const QStringList bin{QStringLiteral("Store All *.bin in Git LFS")};
    QCOMPARE(texts({QStringLiteral("new.txt")}), QStringList());
    QCOMPARE(texts({QStringLiteral("noextension")}), QStringList());
    QCOMPARE(texts({QStringLiteral("dir/")}), QStringList());
    QCOMPARE(texts({QStringLiteral("new.bin"), QStringLiteral("new.dat")}), QStringList());
    QCOMPARE(texts({}, {QStringLiteral("old.bin")}), QStringList()); // this repository does not use Git LFS
    QCOMPARE(texts({QStringLiteral("new.bin"), QStringLiteral("dir/new2.bin")}), bin);

    // Asks, because of the versioned file.
    QString question;
    QTimer::singleShot(0, this, [&question]() {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        question = box->text();
        box->defaultButton()->click();
    });
    actions.actionsFor(m_repo->root(), {QStringLiteral("new.bin")}, {}).constFirst()->trigger();
    QVERIFY2(question.startsWith(QLatin1String("1 file *.bin")), qPrintable(question));
    QCOMPARE(texts({QStringLiteral("new.bin")}), QStringList()); // has a rule now
    QVERIFY(m_repo->status().contains(QLatin1String("A  .gitattributes\n")));

    // Both the rule and the versioned file belong to the next commit.
    CommitDialog dialog(m_repo->root());
    QCOMPARE(dialog.draft()->checkedPaths(), QStringList({QStringLiteral(".gitattributes"), QStringLiteral("old.bin")}));
    QCOMPARE(commit(&dialog), QString());
    QVERIFY(isPointer("HEAD:old.bin"));
    m_repo->write(QStringLiteral("old.dat"), binary);
    m_repo->git("add old.dat");
    QCOMPARE(texts({}, {QStringLiteral("old.dat")}), QStringList{QStringLiteral("Store All *.dat in Git LFS")}); // it does now
}

void GitLfsTest::testRulesNotCommitted()
{
    setUp();
    m_repo->write(QStringLiteral(".gitattributes"), "*.psd filter=lfs\n*.x filter=lfs\n");
    m_repo->write(m_name, m_picture);
    CommitDialog dialog(m_repo->root(), nullptr, {m_name});
    auto *bar = dialog.findChild<KMessageWidget *>(QStringLiteral("gitCommitLfs"));
    QVERIFY(!bar->isHidden());
    QVERIFY(bar->text().contains(QLatin1String(".gitattributes")));
    dialog.draft()->setCheckState(QStringLiteral(".gitattributes"), Qt::Checked);
    QVERIFY(bar->isHidden());
}

void GitLfsTest::testProgress()
{
    setUp();
    for (const bool fails : {false, true}) {
        qputenv("FAKE_EXIT", fails ? "1" : "0");
        GitJob job(GitJob::Operation::DownloadLfs, m_repo->root());
        job.setAutoDelete(false);
        QSignalSpy messages(&job, &KJob::infoMessage);
        QSignalSpy finished(&job, &KJob::result);
        job.start();
        QVERIFY(finished.wait());
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages.at(0).at(1).toString(), QStringLiteral("Downloading LFS objects, 12 MB | 3.4 MB/s"));
        QCOMPARE(job.percent(), 100UL);
        QCOMPARE(job.errorText(), fails ? QStringLiteral("something else") : QString()); // without the progress
    }
    qunsetenv("FAKE_EXIT");
}

void GitLfsTest::testMissingFiles()
{
    setUp();
    const GitRepository repository(m_repo->root());
    const QByteArray pointer = "version https://git-lfs.github.com/spec/v1\noid sha256:0\nsize 7000\n";
    m_repo->write(m_name, m_picture);
    m_repo->write(QStringLiteral("small.psd"), "small");
    m_repo->commitAll("pictures");
    QCOMPARE(repository.missingLfsFiles(), 0);
    m_repo->write(m_name, pointer);
    m_repo->write(QStringLiteral("a.txt"), pointer); // has no rule
    QCOMPARE(repository.missingLfsFiles(), 1);
    m_repo->git("config lfs.fetchexclude *.psd"); // on purpose
    QCOMPARE(repository.missingLfsFiles(), 0);
}

namespace
{
const QByteArray Server = R"({"ours":[{"id":"1","path":"hero.psd","owner":{"name":"Me"},"locked_at":"2026-12-19T22:50:06Z"}],)"
                          R"("theirs":[{"id":"2","path":"art/b.psd","owner":{"name":"Kim"},"locked_at":"2026-12-18T10:00:00Z"}]})";
const QString Theirs = QStringLiteral("art/b.psd");

/// Clicks a button of the next question. @return Its text, when it was asked.
std::shared_ptr<QString> answer(QMessageBox::ButtonRole role)
{
    auto text = std::make_shared<QString>();
    auto *timer = new QTimer(qApp);
    QObject::connect(timer, &QTimer::timeout, timer, [timer, text, role]() {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box) {
            return;
        }
        timer->stop();
        timer->deleteLater();
        *text = box->text();
        const QList<QAbstractButton *> buttons = box->buttons();
        for (QAbstractButton *button : buttons) {
            if (box->buttonRole(button) == role) {
                button->click();
                return;
            }
        }
        box->reject();
    });
    timer->start(10);
    return text;
}
}

void GitLfsTest::testLocks()
{
    setUp();
    m_repo->write(QStringLiteral(".gitattributes"), "*.psd filter=lfs diff=lfs merge=lfs -text lockable\n");
    m_repo->write(m_name, m_picture);
    m_repo->write(Theirs, m_picture);
    m_repo->commitAll("pictures");
    QVERIFY(GitRepository(m_repo->root()).hasLockableFiles());
    m_repo->write(QStringLiteral(".git/lfs-server"), Server);
    m_repo->write(m_name, m_picture + m_picture);
    m_repo->write(Theirs, m_picture + m_picture);

    CommitDialog dialog(m_repo->root()); // asks the server by itself
    const LfsLocks *locks = LfsLocks::of(m_repo->root());
    QVERIFY(!locks->isKnown());
    QTRY_VERIFY(locks->isKnown() && !locks->isBusy());
    QCOMPARE(locks->locks().size(), 2);
    QVERIFY(locks->lockOf(m_name).ours);
    QVERIFY(locks->description(Theirs).startsWith(QLatin1String("Locked by Kim since")));
    QCOMPARE(locks->description(QStringLiteral("a.txt")), QString());

    const GitFileModel *files = dialog.findChild<GitFileList *>()->files();
    const auto data = [files](const QString &path, int column, int role) {
        return files->indexOf(path).siblingAtColumn(column).data(role);
    };
    QCOMPARE(data(Theirs, GitFileModel::LockColumn, Qt::DisplayRole).toString(), QStringLiteral("Kim"));
    QVERIFY(data(Theirs, GitFileModel::PathColumn, Qt::ToolTipRole).toString().contains(QLatin1String("Locked by Kim")));
    QVERIFY(data(Theirs, GitFileModel::StatusColumn, Qt::DecorationRole).isValid());
    QVERIFY(!data(m_name, GitFileModel::StatusColumn, Qt::DecorationRole).isValid()); // ours
    QVERIFY(!dialog.findChild<GitFileList *>()->header()->isSectionHidden(GitFileModel::LockColumn));

    // A note about the file of Kim.
    auto *bar = dialog.findChild<KMessageWidget *>(QStringLiteral("gitCommitLfs"));
    QVERIFY(!bar->isHidden() && bar->text().contains(QLatin1String("Kim")));
    dialog.draft()->setCheckState(Theirs, Qt::Unchecked);
    QVERIFY(bar->isHidden());
}

void GitLfsTest::testLocksOffline()
{
    setUp();
    m_repo->write(QStringLiteral(".git/lfs-server"), Server);
    LfsLocks *locks = LfsLocks::of(m_repo->root());
    locks->refresh();
    QTRY_VERIFY(!locks->isBusy());
    QCOMPARE(locks->error(), QString());
    // What was known stays, with the error.
    m_repo->write(QStringLiteral(".git/offline"), "");
    locks->refresh();
    QTRY_VERIFY(!locks->isBusy());
    QVERIFY(locks->error().contains(QLatin1String("refused")));
    QCOMPARE(locks->locks().size(), 2);
    // Not again and again.
    locks->refreshIfOld();
    QVERIFY(!locks->isBusy());
}

void GitLfsTest::testLockMenu()
{
    setUp();
    m_repo->write(QStringLiteral(".git/lfs-server"), Server);
    for (const QString &name : {m_name, Theirs, QStringLiteral("free.psd")}) {
        m_repo->write(name, m_picture);
    }
    m_repo->commitAll("pictures");
    LfsLocks *locks = LfsLocks::of(m_repo->root());
    locks->refresh();
    QTRY_VERIFY(!locks->isBusy());
    LfsActions actions;
    const auto menu = [&](const QStringList &files) -> QMenu * {
        const QList<QAction *> offered = actions.actionsFor(m_repo->root(), {}, files);
        return offered.isEmpty() ? nullptr : offered.constLast()->menu();
    };
    const auto action = [](QMenu *menu, const char *name) {
        return menu->findChild<QAction *>(QLatin1String(name));
    };
    const auto calls = [this]() {
        const QByteArray result = m_repo->read(QStringLiteral(".git/lfs-calls"));
        QFile::remove(m_repo->path(QStringLiteral(".git/lfs-calls")));
        return result;
    };
    QVERIFY(!menu({QStringLiteral("a.txt")}));
    QMenu *free = menu({QStringLiteral("free.psd"), QStringLiteral("a.txt")});
    QVERIFY(action(free, "gitLfsLock")->isEnabled() && !action(free, "gitLfsUnlock")->isEnabled());
    action(free, "gitLfsLock")->trigger();
    QTRY_VERIFY(!locks->isBusy());
    QCOMPARE(calls(), QByteArray("lock -- free.psd\n"));

    QMenu *ours = menu({m_name});
    QVERIFY(!action(ours, "gitLfsLock")->isEnabled() && action(ours, "gitLfsUnlock")->isEnabled());
    action(ours, "gitLfsUnlock")->trigger(); // without a question
    QTRY_VERIFY(!locks->isBusy());
    QCOMPARE(calls(), QByteArray("unlock -- hero.psd\n"));

    // With changes: asks, then forces.
    m_repo->write(QStringLiteral(".git/changed"), "");
    auto question = answer(QMessageBox::DestructiveRole);
    action(menu({m_name}), "gitLfsUnlock")->trigger();
    QTRY_VERIFY(question->contains(QLatin1String("not committed")));
    QTRY_VERIFY(m_repo->read(QStringLiteral(".git/lfs-calls")).endsWith("unlock --force -- hero.psd\n"));
    QTRY_VERIFY(!locks->isBusy());
    calls();

    // Of somebody else: names the owner, and does nothing without a yes.
    question = answer(QMessageBox::RejectRole);
    action(menu({Theirs}), "gitLfsUnlock")->trigger();
    QVERIFY(question->contains(QLatin1String("locked by Kim")));
    QVERIFY(!locks->isBusy());
    QCOMPARE(calls(), QByteArray());
    question = answer(QMessageBox::DestructiveRole);
    action(menu({Theirs}), "gitLfsUnlock")->trigger();
    QTRY_VERIFY(!locks->isBusy());
    QCOMPARE(calls(), QByteArray("unlock --force --id=2\n"));
}

void GitLfsTest::testLocksWindow()
{
    setUp();
    m_repo->write(QStringLiteral(".git/lfs-server"), Server);
    LfsLocksWindow *window = LfsLocksWindow::open(m_repo->root(), nullptr);
    const LfsLocks *locks = LfsLocks::of(m_repo->root());
    auto *list = window->findChild<QTreeWidget *>();
    auto *state = window->findChild<QLabel *>(QStringLiteral("gitLfsLocksState"));
    auto *unlock = window->findChild<QPushButton *>(QStringLiteral("gitLfsUnlock"));
    QCOMPARE(state->text(), QStringLiteral("Asking the server…"));
    QTRY_COMPARE(state->text(), QStringLiteral("2 files are locked."));
    QCOMPARE(list->topLevelItem(0)->text(1), QStringLiteral("Kim"));
    QCOMPARE(list->topLevelItem(1)->text(1), QStringLiteral("Me (you)"));
    QVERIFY(!unlock->isEnabled());
    list->topLevelItem(1)->setSelected(true);
    QCOMPARE(unlock->text(), QStringLiteral("Unlock"));
    list->topLevelItem(0)->setSelected(true);
    QCOMPARE(unlock->text(), QStringLiteral("Force Unlock…"));

    m_repo->write(QStringLiteral(".git/offline"), "");
    QCOMPARE(LfsLocksWindow::open(m_repo->root(), nullptr), window); // the same one, reads again
    QTRY_VERIFY(!locks->isBusy());
    QVERIFY(state->text().contains(QLatin1String("last known")) && state->text().contains(QLatin1String("refused")));
    QCOMPARE(list->selectedItems().size(), 2);
    if (const QString file = qEnvironmentVariable("ORCINUS_GIT_SCREENSHOT"); !file.isEmpty()) {
        QVERIFY(window->grab().save(file));
    }
    window->close();
}

void GitLfsTest::testRealDownload()
{
    qputenv("PATH", m_originalPath);
    if (QStandardPaths::findExecutable(QStringLiteral("git-lfs")).isEmpty()) {
        QSKIP("git-lfs is not installed");
    }
    setUp();
    m_repo->write(m_name, m_picture);
    m_repo->commitAll("picture");
    const QTemporaryDir remote;
    m_repo->git(QByteArray("init -q --bare -b main " + remote.path().toUtf8()).constData());
    m_repo->git(QByteArray("remote add origin " + remote.path().toUtf8()).constData());
    GitJob *push = GitOperations::instance()->start(GitJob::Operation::Push, m_repo->root(), {QStringLiteral("origin"), QStringLiteral("main")}, nullptr);
    QSignalSpy messages(push, &KJob::infoMessage);
    QTRY_VERIFY(!GitOperations::instance()->isRunning(m_repo->root()));
    const bool shown = std::any_of(messages.cbegin(), messages.cend(), [](const QList<QVariant> &arguments) {
        return arguments.at(1).toString().startsWith(QLatin1String("Uploading LFS objects"));
    });
    QVERIFY(shown);

    // Cloned without Git LFS: there are only pointers, and it is not set up either.
    const TestRepository clone;
    clone.git(QByteArray("remote add origin " + remote.path().toUtf8()).constData());
    clone.git("pull -q origin main");
    QVERIFY(clone.read(m_name).startsWith("version https://git-lfs"));
    FakeContext context;
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(clone.root(), clone.root());
    panel.activate();
    QVERIFY(updated.wait());
    auto *label = panel.widget()->findChild<QLabel *>(QStringLiteral("gitMissingLfs"));
    QVERIFY(!label->isHidden());
    QVERIFY2(label->text().startsWith(QLatin1String("1 file ")), qPrintable(label->text()));
    Q_EMIT label->linkActivated(QStringLiteral("download"));
    QVERIFY(!label->text().contains(QLatin1String("href"))); // not twice
    QTRY_COMPARE(clone.read(m_name), m_picture);
    QTRY_VERIFY(label->isHidden());
    QCOMPARE(clone.status(), QString());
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

    // Rules for names with special characters.
    const GitRepository repository(m_repo->root());
    for (const QString &name : {QStringLiteral("a b.[x"), QStringLiteral("no [type] ü")}) {
        m_repo->write(name, m_picture);
        QCOMPARE(repository.storeInLfs(name), QString());
        QCOMPARE(repository.lfsFiles({name}).paths, QStringList{name});
        QVERIFY(QFile::remove(m_repo->path(name)));
    }
    m_repo->git("checkout -q .gitattributes");

    // Push, also if the hook is missing: the content has to arrive.
    const QTemporaryDir remote;
    m_repo->git(QByteArray("init -q --bare " + remote.path().toUtf8()).constData());
    m_repo->git(QByteArray("remote add origin " + remote.path().toUtf8()).constData());
    m_repo->git("config push.autoSetupRemote true");
    QVERIFY(QFile::remove(m_repo->path(QStringLiteral(".git/hooks/pre-push"))));
    startPush(m_repo->root(), nullptr);
    QTRY_VERIFY(!GitOperations::instance()->isRunning(m_repo->root()));
    const QString hash = m_repo->git("cat-file blob HEAD:hero.psd").section(QLatin1String("sha256:"), 1).left(64);
    QFile content(remote.filePath(QStringLiteral("lfs/objects/%1/%2/%3").arg(hash.left(2), hash.mid(2, 2), hash)));
    QVERIFY2(content.open(QIODevice::ReadOnly), qPrintable(content.fileName()));
    QCOMPARE(content.readAll(), m_picture);
}

void GitLfsTest::testRealLocks()
{
    // A clone of a repository on a real server, with the file level.psd that nobody has locked. Not run by default.
    const QString root = qEnvironmentVariable("ORCINUS_GIT_LFS_CLONE");
    if (root.isEmpty()) {
        QSKIP("ORCINUS_GIT_LFS_CLONE is not set");
    }
    qputenv("PATH", m_originalPath);
    const QString name = QStringLiteral("level.psd");
    const QString file = root + QLatin1Char('/') + name;
    LfsLocks *locks = LfsLocks::of(root);
    const auto wait = [locks]() {
        return QTest::qWaitFor(
            [locks]() {
                return !locks->isBusy();
            },
            30000);
    };
    QVERIFY(!QFileInfo(file).isWritable());
    locks->lock({name}, nullptr);
    QVERIFY(wait());
    QCOMPARE(locks->error(), QString());
    QVERIFY(locks->lockOf(name).ours);
    QVERIFY(QFileInfo(file).isWritable());
    QFile content(file);
    QVERIFY(content.open(QIODevice::Append) && content.write("x") == 1);
    content.close();
    const auto question = answer(QMessageBox::DestructiveRole);
    locks->unlock({locks->lockOf(name)}, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(!question->isEmpty(), 30000);
    QVERIFY(wait());
    QCOMPARE(locks->locks().size(), 0);
    QVERIFY(locks->isKnown());
}

QTEST_MAIN(GitLfsTest)

#include "gitlfstest.moc"
