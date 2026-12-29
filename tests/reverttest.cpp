/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "changeactions.h"
#include "gitfilelist.h"
#include "gitrepository.h"
#include "revertdialog.h"
#include "testrepository.h"

#include <QApplication>
#include <QCheckBox>
#include <QFile>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QTimer>

#include <memory>

class RevertTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void testModifiedDeletedRenamed();
    void testPartlyStaged();
    void testAddedStaysOnDisk();
    void testDeleteAdded();
    void testAddedAndChangedAfterwards();
    void testFirstCommit();
    void testNewFileWhereOneWasDeleted();
    void testOnlyTheChosenFiles();
    void testConflictsAndUntrackedAreLeftOut();

    void testDialogListsTheChosenFolder();
    void testDialogRevertsCheckedFiles();
    void testDialogDeletesAddedFiles();
    void testDialogHasNoPartialCheck();
    void testDialogCheckLinks();
    void testDialogKeepsAllWhenTrashFails();

    void testActionsOffered();
    void testUndoAdd();
    void testStopVersioning();
    void testStopVersioningAndIgnore();

private:
    /// Plans the revert of @p paths (all changes if empty), removes what would go to the trash, and reverts.
    QString revert(const QStringList &paths = {}, bool deleteAdded = false);
    QList<GitStatus::Entry> entries(const QStringList &paths = {}) const;

    /// Clicks Revert and waits. @return The error.
    QString revert(RevertDialog *dialog);
    /// Triggers @p action of @p actions and clicks the button @p button of the question.
    void triggerAndAnswer(const QList<QAction *> &actions, const QString &action, const QString &button);
    QByteArray trashed(const QString &name) const;

    std::unique_ptr<TestRepository> m_repo;
    QTemporaryDir m_data;
    GitRepository::RevertPlan m_plan;
};

void RevertTest::initTestCase()
{
    isolateGit();
    // The trash of the tests. KIO uses the one in the home folder only for files on the same disk.
    QVERIFY(m_data.isValid());
    qputenv("HOME", m_data.path().toUtf8());
    qputenv("XDG_DATA_HOME", m_data.path().toUtf8());
}

void RevertTest::init()
{
    m_repo = std::make_unique<TestRepository>();
    m_repo->write(QStringLiteral("a.txt"), "a\n");
    m_repo->write(QStringLiteral("b.txt"), "b\n");
    m_repo->write(QStringLiteral("dir/c.txt"), "c\n");
    m_repo->commitAll("First");
}

QList<GitStatus::Entry> RevertTest::entries(const QStringList &paths) const
{
    QList<GitStatus::Entry> chosen;
    const QList<GitStatus::Entry> all = GitRepository(m_repo->root()).changes().sortedEntries();
    for (const GitStatus::Entry &entry : all) {
        if (paths.isEmpty() || paths.contains(entry.path)) {
            chosen.append(entry);
        }
    }
    return chosen;
}

QString RevertTest::revert(const QStringList &paths, bool deleteAdded)
{
    const GitRepository repository(m_repo->root());
    m_plan = repository.revertPlan(entries(paths), deleteAdded);
    for (const QString &path : std::as_const(m_plan.toTrash)) {
        if (!QFile::remove(m_repo->path(path))) {
            return QStringLiteral("cannot remove ") + path;
        }
    }
    return repository.revert(m_plan);
}

void RevertTest::testModifiedDeletedRenamed()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    QVERIFY(QFile::remove(m_repo->path(QStringLiteral("b.txt"))));
    m_repo->git("mv dir/c.txt dir/d.txt");
    QCOMPARE(revert(), QString());
    QCOMPARE(m_plan.toTrash, QStringList({QStringLiteral("a.txt"), QStringLiteral("dir/d.txt")}));
    QCOMPARE(m_repo->status(), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("a\n"));
    QCOMPARE(m_repo->read(QStringLiteral("b.txt")), QByteArray("b\n"));
    QCOMPARE(m_repo->read(QStringLiteral("dir/c.txt")), QByteArray("c\n"));
    QVERIFY(!QFile::exists(m_repo->path(QStringLiteral("dir/d.txt"))));
}

void RevertTest::testPartlyStaged()
{
    m_repo->write(QStringLiteral("a.txt"), "a\nstaged\n");
    m_repo->git("add a.txt");
    m_repo->write(QStringLiteral("a.txt"), "a\nstaged\nunstaged\n");
    QCOMPARE(revert(), QString());
    QCOMPARE(m_repo->status(), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("a\n"));
}

void RevertTest::testAddedStaysOnDisk()
{
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    m_repo->git("add new.txt");
    QCOMPARE(revert(), QString());
    QVERIFY(m_plan.toTrash.isEmpty());
    QCOMPARE(m_repo->status(), QStringLiteral("?? new.txt\n"));
    QCOMPARE(m_repo->read(QStringLiteral("new.txt")), QByteArray("new\n"));
}

void RevertTest::testDeleteAdded()
{
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    m_repo->git("add new.txt");
    QCOMPARE(revert({}, true), QString());
    QCOMPARE(m_plan.toTrash, QStringList(QStringLiteral("new.txt")));
    QCOMPARE(m_repo->status(), QString());
}

void RevertTest::testAddedAndChangedAfterwards()
{
    // "git rm --cached" refuses such a file without "-f".
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    m_repo->git("add new.txt");
    m_repo->write(QStringLiteral("new.txt"), "new\nmore\n");
    QCOMPARE(revert(), QString());
    QCOMPARE(m_repo->status(), QStringLiteral("?? new.txt\n"));
    QCOMPARE(m_repo->read(QStringLiteral("new.txt")), QByteArray("new\nmore\n"));
}

void RevertTest::testFirstCommit()
{
    m_repo = std::make_unique<TestRepository>();
    m_repo->write(QStringLiteral("first.txt"), "first\n");
    m_repo->git("add first.txt");
    QCOMPARE(revert(), QString());
    QCOMPARE(m_repo->status(), QStringLiteral("?? first.txt\n"));
}

void RevertTest::testNewFileWhereOneWasDeleted()
{
    // Renamed, and a new file has the old name: git would overwrite it.
    m_repo->git("mv a.txt e.txt");
    m_repo->write(QStringLiteral("a.txt"), "another\n");
    QCOMPARE(revert({QStringLiteral("e.txt")}), QString());
    QCOMPARE(m_plan.toTrash, QStringList({QStringLiteral("e.txt"), QStringLiteral("a.txt")}));
    QCOMPARE(m_repo->status(), QString());
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("a\n"));
}

void RevertTest::testOnlyTheChosenFiles()
{
    // Odd names are no patterns for git.
    m_repo->write(QStringLiteral("*.txt"), "star\n");
    m_repo->write(QStringLiteral(":x ä.txt"), "colon\n");
    m_repo->commitAll("Odd");
    m_repo->write(QStringLiteral("*.txt"), "changed\n");
    m_repo->write(QStringLiteral(":x ä.txt"), "changed\n");
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    QCOMPARE(revert({QStringLiteral("*.txt"), QStringLiteral(":x ä.txt")}), QString());
    QCOMPARE(m_repo->status(), QStringLiteral(" M a.txt\n"));
    QCOMPARE(m_repo->read(QStringLiteral("*.txt")), QByteArray("star\n"));
}

void RevertTest::testConflictsAndUntrackedAreLeftOut()
{
    m_repo->git("switch -q -c other");
    m_repo->write(QStringLiteral("a.txt"), "other\n");
    m_repo->commitAll("Other");
    m_repo->git("switch -q main");
    m_repo->write(QStringLiteral("a.txt"), "main\n");
    m_repo->commitAll("Main");
    m_repo->git("merge -q other", true);
    m_repo->write(QStringLiteral("untracked.txt"), "untracked\n");
    const GitRepository::RevertPlan plan = GitRepository(m_repo->root()).revertPlan(entries(), true);
    QVERIFY(plan.restored.isEmpty());
    QVERIFY(plan.unadded.isEmpty());
    QVERIFY(plan.toTrash.isEmpty());
}

QString RevertTest::revert(RevertDialog *dialog)
{
    QSignalSpy finished(dialog, &RevertDialog::finished);
    dialog->findChild<QPushButton *>(QStringLiteral("gitRevertButton"))->click();
    if (!finished.wait(10000)) {
        return QStringLiteral("no answer");
    }
    return finished.constFirst().constFirst().toString();
}

QByteArray RevertTest::trashed(const QString &name) const
{
    QFile file(m_data.path() + QStringLiteral("/Trash/files/") + name);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void RevertTest::testDialogListsTheChosenFolder()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("dir/c.txt"), "changed\n");
    m_repo->write(QStringLiteral("dir/new.txt"), "untracked\n");
    RevertDialog dialog(m_repo->root(), nullptr, {QStringLiteral("dir/")});
    QCOMPARE(dialog.files()->files()->paths(), QStringList(QStringLiteral("dir/c.txt")));
    QCOMPARE(dialog.files()->files()->checkState(QStringLiteral("dir/c.txt")), Qt::Checked);
    QCOMPARE(dialog.files()->currentPath(), QStringLiteral("dir/c.txt"));
}

void RevertTest::testDialogRevertsCheckedFiles()
{
    m_repo->write(QStringLiteral("a.txt"), "changed a\n");
    m_repo->write(QStringLiteral("b.txt"), "changed b\n");
    RevertDialog dialog(m_repo->root());
    dialog.show();
    QTRY_VERIFY(dialog.diffText().contains(QLatin1String("+changed a")));
    dialog.files()->files()->setCheckState(QStringLiteral("b.txt"), Qt::Unchecked);
    QCOMPARE(dialog.findChild<QLabel *>(QStringLiteral("gitRevertCount"))->text(), QStringLiteral("1 of 2 files checked"));
    QCOMPARE(revert(&dialog), QString());
    QCOMPARE(m_repo->status(), QStringLiteral(" M b.txt\n"));
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("a\n"));
    QCOMPARE(trashed(QStringLiteral("a.txt")), QByteArray("changed a\n"));
    QVERIFY(!dialog.isVisible());
}

void RevertTest::testDialogDeletesAddedFiles()
{
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    m_repo->git("add new.txt");
    RevertDialog dialog(m_repo->root());
    dialog.setDeleteAdded(true);
    QCOMPARE(revert(&dialog), QString());
    QCOMPARE(m_repo->status(), QString());
    QVERIFY(!QFile::exists(m_repo->path(QStringLiteral("new.txt"))));
    QCOMPARE(trashed(QStringLiteral("new.txt")), QByteArray("new\n"));
}

void RevertTest::testDialogHasNoPartialCheck()
{
    m_repo->write(QStringLiteral("a.txt"), "a\nstaged\n");
    m_repo->git("add a.txt");
    m_repo->write(QStringLiteral("a.txt"), "a\nstaged\nunstaged\n");
    RevertDialog dialog(m_repo->root());
    GitFileModel *model = dialog.files()->files();
    const QModelIndex index = model->indexOf(QStringLiteral("a.txt"));
    QVERIFY(!(model->flags(index) & Qt::ItemIsUserTristate));
    model->setCheckState(QStringLiteral("a.txt"), Qt::Unchecked);
    QCOMPARE(model->nextCheckState(QStringLiteral("a.txt")), Qt::Checked);
    QVERIFY(model->setData(index, int(Qt::PartiallyChecked), Qt::CheckStateRole));
    QCOMPARE(model->checkState(QStringLiteral("a.txt")), Qt::Checked);
}

void RevertTest::testDialogCheckLinks()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    QVERIFY(QFile::remove(m_repo->path(QStringLiteral("b.txt"))));
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    m_repo->git("add new.txt");
    RevertDialog dialog(m_repo->root());
    auto *links = dialog.findChild<QLabel *>(QStringLiteral("gitRevertCheck"));
    GitFileModel *model = dialog.files()->files();
    const auto checked = [model]() {
        QStringList paths;
        const QStringList all = model->paths();
        for (const QString &path : all) {
            if (model->checkState(path) == Qt::Checked) {
                paths.append(path);
            }
        }
        return paths;
    };
    Q_EMIT links->linkActivated(QStringLiteral("none"));
    QCOMPARE(checked(), QStringList());
    QVERIFY(!dialog.findChild<QPushButton *>(QStringLiteral("gitRevertButton"))->isEnabled());
    Q_EMIT links->linkActivated(QStringLiteral("added"));
    QCOMPARE(checked(), QStringList(QStringLiteral("new.txt")));
    Q_EMIT links->linkActivated(QStringLiteral("deleted"));
    QCOMPARE(checked(), QStringList(QStringLiteral("b.txt")));
    Q_EMIT links->linkActivated(QStringLiteral("modified"));
    QCOMPARE(checked(), QStringList(QStringLiteral("a.txt")));
}

void RevertTest::testDialogKeepsAllWhenTrashFails()
{
    m_repo->write(QStringLiteral("a.txt"), "changed a\n");
    m_repo->write(QStringLiteral("dir/c.txt"), "changed c\n");
    // A file in a folder without write permission cannot be moved.
    QVERIFY(QFile::setPermissions(m_repo->path(QStringLiteral("dir")), QFile::ReadOwner | QFile::ExeOwner));
    RevertDialog dialog(m_repo->root());
    // The error is shown in a message box; close it once it is there.
    QTimer closer;
    bool shown = false;
    connect(&closer, &QTimer::timeout, this, [&shown]() {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            shown = true;
            box->close();
        }
    });
    closer.start(20);
    const QString error = revert(&dialog);
    QTRY_VERIFY(shown);
    QFile::setPermissions(m_repo->path(QStringLiteral("dir")), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QVERIFY(error.startsWith(QLatin1String("The files could not be moved to the trash")));
    QCOMPARE(m_repo->read(QStringLiteral("dir/c.txt")), QByteArray("changed c\n"));
    // a.txt may be in the trash already, but git has not restored it.
    QVERIFY(m_repo->status().contains(QLatin1String("a.txt")));
    QVERIFY(m_repo->status().contains(QLatin1String("dir/c.txt")));
}

void RevertTest::triggerAndAnswer(const QList<QAction *> &actions, const QString &action, const QString &button)
{
    QTimer answerer;
    connect(&answerer, &QTimer::timeout, this, [&button]() {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            const QList<QAbstractButton *> buttons = box->buttons();
            for (QAbstractButton *candidate : buttons) {
                if (candidate->text() == button) {
                    candidate->click();
                }
            }
        }
    });
    answerer.start(20);
    for (QAction *candidate : actions) {
        if (candidate->objectName() == action) {
            candidate->trigger();
            return;
        }
    }
    QFAIL("no such action");
}

void RevertTest::testActionsOffered()
{
    ChangeActions changeActions;
    const auto names = [&](const QList<ChangeActions::Item> &items) {
        QStringList result;
        const QList<QAction *> actions = changeActions.actionsFor(m_repo->root(), items);
        for (const QAction *action : actions) {
            result.append(action->objectName());
        }
        return result.join(QLatin1Char(' '));
    };
    const auto modified = KVersionControlPlugin::LocallyModifiedUnstagedVersion;
    QCOMPARE(names({}), QString());
    QCOMPARE(names({{QStringLiteral("a.txt"), modified}}), QStringLiteral("gitRevert gitStashChanges gitStopVersioning"));
    QCOMPARE(names({{QStringLiteral("a.txt"), KVersionControlPlugin::NormalVersion}}), QStringLiteral("gitStopVersioning"));
    QCOMPARE(names({{QStringLiteral("n.txt"), KVersionControlPlugin::AddedVersion}}), QStringLiteral("gitRevert gitStashChanges gitUndoAdd"));
    QCOMPARE(names({{QStringLiteral("b.txt"), KVersionControlPlugin::RemovedVersion}}), QStringLiteral("gitRevert gitStashChanges"));
    QCOMPARE(names({{QStringLiteral("a.txt"), KVersionControlPlugin::NormalVersion}, {QStringLiteral("n.txt"), KVersionControlPlugin::AddedVersion}}),
             QStringLiteral("gitRevert gitStashChanges"));
    QCOMPARE(names({{QStringLiteral("x.txt"), KVersionControlPlugin::ConflictingVersion}}),
             QStringLiteral("gitEditConflicts gitUseMine gitUseTheirs gitMarkResolved"));
    QCOMPARE(names({{QStringLiteral("x.txt"), KVersionControlPlugin::ConflictingVersion}, {QStringLiteral("a.txt"), modified}}),
             QStringLiteral("gitRevert gitStashChanges"));
    // A folder shows the most important change below it.
    QCOMPARE(names({{QStringLiteral("dir/"), modified}}), QStringLiteral("gitRevert gitStashChanges gitStopVersioning"));
    QCOMPARE(changeActions.actionsFor(m_repo->root(), {{QStringLiteral("dir/"), modified}}).constLast()->text(),
             QStringLiteral("Stop Versioning (Keep Files)"));
    QCOMPARE(changeActions.actionsFor(m_repo->root(), {{QStringLiteral("a.txt"), modified}}).constLast()->text(),
             QStringLiteral("Stop Versioning (Keep File)"));
}

void RevertTest::testUndoAdd()
{
    m_repo->write(QStringLiteral("n.txt"), "new\n");
    m_repo->write(QStringLiteral("dir/m.txt"), "new\n");
    m_repo->git("add n.txt dir/m.txt");
    ChangeActions changeActions;
    const QList<QAction *> actions = changeActions.actionsFor(
        m_repo->root(),
        {{QStringLiteral("n.txt"), KVersionControlPlugin::AddedVersion}, {QStringLiteral("dir/m.txt"), KVersionControlPlugin::AddedVersion}});
    triggerAndAnswer(actions, QStringLiteral("gitUndoAdd"), QString());
    QCOMPARE(m_repo->status(), QStringLiteral("?? dir/m.txt\n?? n.txt\n"));
}

void RevertTest::testStopVersioning()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    ChangeActions changeActions;
    const QList<QAction *> actions =
        changeActions.actionsFor(m_repo->root(), {{QStringLiteral("a.txt"), KVersionControlPlugin::LocallyModifiedUnstagedVersion}});
    triggerAndAnswer(actions, QStringLiteral("gitStopVersioning"), QStringLiteral("Cancel"));
    QCOMPARE(m_repo->status(), QStringLiteral(" M a.txt\n"));
    triggerAndAnswer(actions, QStringLiteral("gitStopVersioning"), QStringLiteral("Stop Versioning"));
    QCOMPARE(m_repo->status(), QStringLiteral("D  a.txt\n?? a.txt\n"));
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("changed\n"));
}

void RevertTest::testStopVersioningAndIgnore()
{
    m_repo->write(QStringLiteral("dir/d.txt"), "d\n");
    m_repo->commitAll("Second");
    ChangeActions changeActions;
    const QList<QAction *> actions = changeActions.actionsFor(m_repo->root(), {{QStringLiteral("dir/"), KVersionControlPlugin::NormalVersion}});
    triggerAndAnswer(actions, QStringLiteral("gitStopVersioning"), QStringLiteral("Stop Versioning and Ignore"));
    QCOMPARE(m_repo->status(), QStringLiteral("D  dir/c.txt\nD  dir/d.txt\n?? .gitignore\n"));
    QCOMPARE(m_repo->read(QStringLiteral(".gitignore")), QByteArray("/dir/\n"));
    QVERIFY(QFile::exists(m_repo->path(QStringLiteral("dir/d.txt"))));
}

QTEST_MAIN(RevertTest)

#include "reverttest.moc"
