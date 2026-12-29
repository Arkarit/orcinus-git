/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitfilelist.h"
#include "diffviewer.h"
#include "state.h"
#include "testrepository.h"

#include <QAbstractItemModelTester>
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QHeaderView>
#include <QMenu>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTest>
#include <QTreeView>

class GitFileListTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void testModel();
    void testHeaderOfAnOlderVersion();
    void testLineCounts();
    void testSameFilesAreNotReset();
    void testSorting();
    void testCheckBoxes();
    void testCheckBoxOfSelectedFiles();
    void testColumnsAreKept();
    void testWidthIsSavedOnlyForColumns();
    void testContextMenu();
    void testCopy();
    void testDiffTool();
    void testUnifiedDiffWithoutTool();

private:
    void fill(GitFileList *list) const;
    /// The paths in the order the list shows them.
    static QStringList shown(const GitFileList &list);

    std::unique_ptr<TestRepository> m_repo;
};

void GitFileListTest::initTestCase()
{
    isolateGit();
}

void GitFileListTest::init()
{
    QFile::remove(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/orcinus-gitstaterc"));
    m_repo = std::make_unique<TestRepository>();
    m_repo->write(QStringLiteral("a.txt"), "1\n2\n3\n");
    m_repo->write(QStringLiteral("b.cpp"), "1\n2\n3\n");
    m_repo->write(QStringLiteral("binary.bin"), QByteArray("\0\1\2", 3));
    m_repo->write(QStringLiteral("old.txt"), "a text long enough to recognize the file\nand a second line\n");
    m_repo->commitAll("start");
    m_repo->write(QStringLiteral("a.txt"), "1\n2\n3\n4\n5\n");
    m_repo->write(QStringLiteral("b.cpp"), "1\n");
    m_repo->write(QStringLiteral("binary.bin"), QByteArray("\0\1\2\3", 4));
    m_repo->git("mv old.txt sub\tnew.txt");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
}

void GitFileListTest::fill(GitFileList *list) const
{
    list->setFiles(m_repo->root(), GitRepository(m_repo->root()).changes().sortedEntries());
}

QStringList GitFileListTest::shown(const GitFileList &list)
{
    QStringList paths;
    for (int group = 0; group < list.model()->rowCount(); ++group) {
        const QModelIndex parent = list.model()->index(group, 0);
        for (int row = 0; row < list.model()->rowCount(parent); ++row) {
            paths.append(list.model()->index(row, 0, parent).data(GitFileModel::PathRole).toString());
        }
    }
    return paths;
}

void GitFileListTest::testModel()
{
    GitFileModel model;
    model.setCheckable(true);
    const QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    model.setFiles(m_repo->root(), GitRepository(m_repo->root()).changes().sortedEntries());
    QCOMPARE(model.rowCount(), 2);
    QCOMPARE(model.index(1, 0).data().toString(), QStringLiteral("Untracked Files (1)"));
    const QModelIndex file = model.indexOf(QStringLiteral("b.cpp"));
    QCOMPARE(file.siblingAtColumn(GitFileModel::ExtensionColumn).data().toString(), QStringLiteral(".cpp"));
    QVERIFY(!file.siblingAtColumn(GitFileModel::ModifiedColumn).data().toString().isEmpty());
    QCOMPARE(file.siblingAtColumn(GitFileModel::SizeColumn).data(GitFileModel::SortRole).toLongLong(), 2);
    QVERIFY(!model.indexOf(QStringLiteral("missing")).isValid());
    model.setFiles(m_repo->root(), {});
    QCOMPARE(model.rowCount(), 0);
}

void GitFileListTest::testHeaderOfAnOlderVersion()
{
    // Saved before there was the last column: it stays hidden, and the others are as the user left them.
    QTreeView old;
    QStandardItemModel model(0, GitFileModel::ColumnCount - 1);
    old.setModel(&model);
    old.header()->setStretchLastSection(false);
    old.header()->setSectionHidden(GitFileModel::StatusColumn, true);
    old.header()->resizeSection(GitFileModel::SizeColumn, 123);
    stateGroup(QStringLiteral("File Lists")).writeEntry("older", old.header()->saveState().toBase64());
    const GitFileList list(GitFileList::Form::Full, QStringLiteral("older"));
    QCOMPARE(list.header()->count(), int(GitFileModel::ColumnCount));
    QVERIFY(list.header()->isSectionHidden(GitFileModel::StatusColumn));
    QCOMPARE(list.header()->sectionSize(GitFileModel::SizeColumn), 123);
    QVERIFY(list.header()->isSectionHidden(GitFileModel::LockColumn));
}

void GitFileListTest::testLineCounts()
{
    GitFileList list(GitFileList::Form::Full, QStringLiteral("test"));
    fill(&list);
    const GitFileModel *model = list.files();
    const auto lines = [model](const QString &path) {
        const QModelIndex index = model->indexOf(path);
        return index.siblingAtColumn(GitFileModel::AddedColumn).data().toString() + QLatin1Char('/')
            + index.siblingAtColumn(GitFileModel::RemovedColumn).data().toString();
    };
    QTRY_COMPARE(lines(QStringLiteral("a.txt")), QStringLiteral("2/0"));
    QCOMPARE(lines(QStringLiteral("b.cpp")), QStringLiteral("0/2"));
    QCOMPARE(lines(QStringLiteral("binary.bin")), QStringLiteral("/"));
    QCOMPARE(lines(QStringLiteral("sub\tnew.txt")), QStringLiteral("0/0")); // renamed, with a tab in the name
    QCOMPARE(lines(QStringLiteral("new.txt")), QStringLiteral("/"));

    const TestRepository empty;
    empty.write(QStringLiteral("first.txt"), "1\n2\n");
    empty.git("add first.txt");
    QCOMPARE(GitRepository(empty.root()).lineCounts().value(QStringLiteral("first.txt")).added, 2);
}

void GitFileListTest::testSameFilesAreNotReset()
{
    GitFileList list(GitFileList::Form::Full, QStringLiteral("test"));
    fill(&list);
    GitFileModel *model = list.files();
    QAbstractItemModelTester tester(model);
    const QModelIndex a = model->indexOf(QStringLiteral("a.txt"));
    QTRY_COMPARE(a.siblingAtColumn(GitFileModel::AddedColumn).data().toInt(), 2);
    QSignalSpy reset(model, &QAbstractItemModel::modelReset);
    QSignalSpy dataChanged(model, &QAbstractItemModel::dataChanged);

    // A file was saved again: the same list, only its data is new.
    m_repo->write(QStringLiteral("a.txt"), "1\n2\n3\n4\n5\n6\n");
    fill(&list);
    QCOMPARE(reset.size(), 0);
    QVERIFY(dataChanged.size() > 0);
    QVERIFY(QPersistentModelIndex(a).isValid());
    // The old count until the new one is read.
    QCOMPARE(a.siblingAtColumn(GitFileModel::AddedColumn).data().toInt(), 2);
    QTRY_COMPARE(a.siblingAtColumn(GitFileModel::AddedColumn).data().toInt(), 3);

    // Another file: the list is built anew.
    m_repo->write(QStringLiteral("another.txt"), "x\n");
    fill(&list);
    QCOMPARE(reset.size(), 1);
    QVERIFY(model->indexOf(QStringLiteral("another.txt")).isValid());
}

void GitFileListTest::testSorting()
{
    GitFileList list(GitFileList::Form::Full, QStringLiteral("test"));
    fill(&list);
    QTRY_COMPARE(list.files()->indexOf(QStringLiteral("a.txt")).siblingAtColumn(GitFileModel::AddedColumn).data().toInt(), 2);
    list.sortByColumn(GitFileModel::RemovedColumn, Qt::DescendingOrder);
    // Within the groups only: the new file stays in the last one.
    QCOMPARE(shown(list).constFirst(), QStringLiteral("b.cpp"));
    QCOMPARE(shown(list).constLast(), QStringLiteral("new.txt"));
    list.sortByColumn(GitFileModel::PathColumn, Qt::AscendingOrder);
    QCOMPARE(shown(list),
             QStringList(
                 {QStringLiteral("a.txt"), QStringLiteral("b.cpp"), QStringLiteral("binary.bin"), QStringLiteral("sub\tnew.txt"), QStringLiteral("new.txt")}));
}

void GitFileListTest::testCheckBoxes()
{
    GitFileList list(GitFileList::Form::Full, QStringLiteral("test"));
    list.setCheckable(true);
    fill(&list);
    GitFileModel *model = list.files();
    model->setCheckState(QStringLiteral("a.txt"), Qt::Checked);
    model->setCheckState(QStringLiteral("binary.bin"), Qt::Checked);
    model->setLocked(QStringLiteral("binary.bin"), true);
    QSignalSpy changed(model, &GitFileModel::checkStateChanged);

    // Space sets all selected files to the same state, but not the locked one.
    list.setCurrentPath(QStringLiteral("a.txt"));
    list.setSelectedPaths({QStringLiteral("a.txt"), QStringLiteral("b.cpp"), QStringLiteral("binary.bin")});
    QTest::keyClick(&list, Qt::Key_Space);
    QCOMPARE(model->checkState(QStringLiteral("a.txt")), Qt::Unchecked);
    QCOMPARE(model->checkState(QStringLiteral("binary.bin")), Qt::Checked);
    QTest::keyClick(&list, Qt::Key_Space);
    QCOMPARE(model->checkState(QStringLiteral("a.txt")), Qt::Checked);
    QCOMPARE(model->checkState(QStringLiteral("b.cpp")), Qt::Checked);
    QCOMPARE(changed.size(), 3);
    QVERIFY(!model->setData(model->indexOf(QStringLiteral("binary.bin")), Qt::Unchecked, Qt::CheckStateRole));
}

// As in TortoiseGit: the check box of one of several selected files is for all of them.
void GitFileListTest::testCheckBoxOfSelectedFiles()
{
    GitFileList list(GitFileList::Form::Full, QStringLiteral("test"));
    list.setCheckable(true);
    fill(&list);
    list.resize(600, 400);
    list.show();
    QVERIFY(QTest::qWaitForWindowExposed(&list));
    GitFileModel *model = list.files();
    const QString a = QStringLiteral("a.txt");
    const QString b = QStringLiteral("b.cpp");
    const QString bin = QStringLiteral("binary.bin");
    model->setCheckState(a, Qt::Checked);
    model->setCheckState(b, Qt::Unchecked);
    model->setCheckState(bin, Qt::Unchecked);
    const auto checkBox = [&list, model](const QString &path) {
        QStyleOptionViewItem option;
        option.initFrom(&list);
        option.rect = list.visualRect(qobject_cast<QSortFilterProxyModel *>(list.model())->mapFromSource(model->indexOf(path)));
        option.features |= QStyleOptionViewItem::HasCheckIndicator;
        return list.style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &option, &list).center();
    };
    const auto selected = [&list]() {
        QStringList paths = list.selectedPaths();
        paths.sort();
        return paths;
    };

    // The clicked file decides; the others follow, and the selection stays.
    list.setCurrentPath(b);
    list.setSelectedPaths({a, b});
    QTest::mouseClick(list.viewport(), Qt::LeftButton, Qt::NoModifier, checkBox(a));
    QCOMPARE(model->checkState(a), Qt::Unchecked);
    QCOMPARE(model->checkState(b), Qt::Unchecked);
    QCOMPARE(model->checkState(bin), Qt::Unchecked);
    QCOMPARE(selected(), QStringList({a, b}));
    QTest::mouseClick(list.viewport(), Qt::LeftButton, Qt::NoModifier, checkBox(b));
    QCOMPARE(model->checkState(a), Qt::Checked);
    QCOMPARE(model->checkState(b), Qt::Checked);
    QCOMPARE(selected(), QStringList({a, b}));

    // The check box of a file that is not selected: only that one, as before.
    QTest::mouseClick(list.viewport(), Qt::LeftButton, Qt::NoModifier, checkBox(bin));
    QCOMPARE(model->checkState(bin), Qt::Checked);
    QTest::mouseClick(list.viewport(), Qt::LeftButton, Qt::NoModifier, checkBox(bin));
    QCOMPARE(model->checkState(bin), Qt::Unchecked);
    QCOMPARE(model->checkState(a), Qt::Checked);
    QCOMPARE(model->checkState(b), Qt::Checked);
    QCOMPARE(selected(), QStringList({a, b}));

    // The mouse moves a little while it is pressed: the selection stays, and nothing is selected
    // from where the click before was.
    list.setCurrentPath(bin);
    list.setSelectedPaths({bin});
    QTest::mouseClick(list.viewport(), Qt::LeftButton, Qt::NoModifier, checkBox(bin)); // the click before
    model->setCheckState(bin, Qt::Unchecked);
    list.setCurrentPath(a);
    list.setSelectedPaths({a, b});
    QTest::mousePress(list.viewport(), Qt::LeftButton, Qt::NoModifier, checkBox(a));
    QMouseEvent move(QEvent::MouseMove,
                     checkBox(a) + QPoint(2, 1),
                     list.viewport()->mapToGlobal(checkBox(a) + QPoint(2, 1)),
                     Qt::NoButton,
                     Qt::LeftButton,
                     Qt::NoModifier);
    QApplication::sendEvent(list.viewport(), &move);
    QTest::mouseRelease(list.viewport(), Qt::LeftButton, Qt::NoModifier, checkBox(a) + QPoint(2, 1));
    QCOMPARE(selected(), QStringList({a, b}));
    QCOMPARE(model->checkState(a), Qt::Unchecked);
    QCOMPARE(model->checkState(b), Qt::Unchecked);
    model->setCheckState(a, Qt::Checked);
    model->setCheckState(b, Qt::Checked);

    // Two quick clicks on the check box of a selected file: twice for all of them.
    QTest::mouseDClick(list.viewport(), Qt::LeftButton, Qt::NoModifier, checkBox(a));
    QCOMPARE(model->checkState(a), Qt::Checked);
    QCOMPARE(model->checkState(b), Qt::Checked);
    QCOMPARE(model->checkState(bin), Qt::Unchecked);
}

void GitFileListTest::testColumnsAreKept()
{
    {
        GitFileList list(GitFileList::Form::Full, QStringLiteral("test"));
        list.setColumnShownByDefault(GitFileModel::ExtensionColumn, false);
        QVERIFY(list.header()->isSectionHidden(GitFileModel::ExtensionColumn));
        QVERIFY(list.header()->isSectionHidden(GitFileModel::SizeColumn));
        list.header()->setSectionHidden(GitFileModel::ExtensionColumn, false);
        list.header()->setSortIndicator(GitFileModel::StatusColumn, Qt::DescendingOrder); // saves
    }
    GitFileList list(GitFileList::Form::Full, QStringLiteral("test"));
    list.setColumnShownByDefault(GitFileModel::ExtensionColumn, false); // not any more: the user chose
    QVERIFY(!list.header()->isSectionHidden(GitFileModel::ExtensionColumn));
    QCOMPARE(list.header()->sortIndicatorSection(), int(GitFileModel::StatusColumn));
    const GitFileList other(GitFileList::Form::Full, QStringLiteral("other"));
    QCOMPARE(other.header()->sortIndicatorSection(), int(GitFileModel::PathColumn));
}

void GitFileListTest::testWidthIsSavedOnlyForColumns()
{
    // Dragging a splitter changes the path column with the mouse button down: that must not write
    // the state file for each pixel (it made the splitter of the commit window crawl).
    const auto saved = []() {
        return stateGroup(QStringLiteral("File Lists")).readEntry("widths", QByteArray());
    };
    GitFileList list(GitFileList::Form::Full, QStringLiteral("widths"));
    fill(&list);
    list.resize(600, 300);
    list.show();
    QVERIFY(QTest::qWaitForWindowExposed(&list));
    QTest::mousePress(list.viewport(), Qt::LeftButton, {}, QPoint(1, 1));
    QVERIFY(QApplication::mouseButtons() & Qt::LeftButton);
    for (int width = 610; width < 700; width += 10) {
        list.resize(width, 300);
        QCoreApplication::processEvents();
    }
    QTest::qWait(700);
    QVERIFY(saved().isEmpty());
    // A column the user drags is saved, once.
    list.header()->resizeSection(GitFileModel::StatusColumn, 150);
    list.header()->resizeSection(GitFileModel::StatusColumn, 160);
    QVERIFY(saved().isEmpty());
    QTRY_VERIFY(!saved().isEmpty());
    QTest::mouseRelease(list.viewport(), Qt::LeftButton, {}, QPoint(1, 1));
}

void GitFileListTest::testContextMenu()
{
    GitFileList list(GitFileList::Form::Full, QStringLiteral("test"));
    fill(&list);
    const auto names = [&list](const QStringList &paths) {
        list.setSelectedPaths(paths);
        QMenu menu;
        list.fillContextMenu(&menu);
        QStringList result;
        const QList<QAction *> actions = menu.actions();
        for (const QAction *action : actions) {
            if (!action->isSeparator() && !action->menu()) {
                result.append(action->objectName());
            }
        }
        return result.join(QLatin1Char(' '));
    };
    QCOMPARE(names({}), QString());
    QCOMPARE(names({QStringLiteral("a.txt")}), QStringLiteral("compare unifiedDiff gitRevert gitStashChanges gitStopVersioning open openWith"));
    QCOMPARE(names({QStringLiteral("new.txt")}), QStringLiteral("gitAdd gitIgnore gitIgnoreType open openWith"));
    list.setCommitOffered(true);
    list.setShowInViewOffered(true);
    QCOMPARE(names({QStringLiteral("a.txt"), QStringLiteral("b.cpp")}), QStringLiteral("unifiedDiff commit gitRevert gitStashChanges gitStopVersioning"));
    QCOMPARE(names({QStringLiteral("a.txt"), QStringLiteral("new.txt")}), QStringLiteral("commit"));
    QVERIFY(QFile::remove(m_repo->path(QStringLiteral("a.txt"))));
    QCOMPARE(names({QStringLiteral("a.txt")}),
             QStringLiteral("compare unifiedDiff commit gitRevert gitStashChanges gitStopVersioning showInView")); // nothing to open
}

void GitFileListTest::testCopy()
{
    GitFileList list(GitFileList::Form::Compact, QStringLiteral("test"));
    fill(&list);
    list.setSelectedPaths({QStringLiteral("a.txt"), QStringLiteral("new.txt")});
    QTest::keySequence(&list, QKeySequence::Copy);
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("a.txt\nnew.txt"));
    QMenu menu;
    list.fillContextMenu(&menu);
    menu.findChild<QAction *>(QStringLiteral("copyFullPaths"))->trigger();
    QCOMPARE(QApplication::clipboard()->text(), m_repo->path(QStringLiteral("a.txt")) + QLatin1Char('\n') + m_repo->path(QStringLiteral("new.txt")));
}

void GitFileListTest::testDiffTool()
{
    // The tool the user set in git; one for the terminal does not count.
    m_repo->git("config diff.tool vimdiff");
    QVERIFY(DiffViewer::tool(m_repo->root()) != QLatin1String("vimdiff"));
    m_repo->git("config diff.guitool mine");
    QCOMPARE(DiffViewer::tool(m_repo->root()), QStringLiteral("mine"));

    QTemporaryDir elsewhere;
    const QString result = elsewhere.filePath(QStringLiteral("result"));
    QProcess::execute(QStringLiteral("git"),
                      {QStringLiteral("-C"),
                       m_repo->root(),
                       QStringLiteral("config"),
                       QStringLiteral("difftool.mine.cmd"),
                       QStringLiteral("cat \"$LOCAL\" \"$REMOTE\" > '%1.part' && mv '%1.part' '%1'").arg(result)});
    GitFileList list(GitFileList::Form::Full, QStringLiteral("test"));
    fill(&list);
    list.setCurrentPath(QStringLiteral("b.cpp"));
    QTest::keyClick(&list, Qt::Key_Return);
    QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(result), 10000);
    QFile file(result);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("1\n2\n3\n1\n"));
}

void GitFileListTest::testUnifiedDiffWithoutTool()
{
    const QByteArray path = qgetenv("PATH");
    // Only git, no diff program.
    QTemporaryDir bin;
    QVERIFY(QFile::link(QStandardPaths::findExecutable(QStringLiteral("git")), bin.filePath(QStringLiteral("git"))));
    qputenv("PATH", bin.path().toUtf8());
    GitFileList list(GitFileList::Form::Full, QStringLiteral("test"));
    fill(&list);
    list.compareWithBase(QStringLiteral("a.txt"));
    const auto *window = list.findChild<QDialog *>(QStringLiteral("gitDiffWindow"));
    const bool hasWindow = window != nullptr;
    const bool hasText = hasWindow && QTest::qWaitFor([window]() {
                             return window->findChild<QPlainTextEdit *>()->toPlainText().contains(QLatin1String("+5"));
                         });
    qputenv("PATH", path);
    QVERIFY(hasWindow);
    QVERIFY(hasText);
}

QTEST_MAIN(GitFileListTest)

#include "gitfilelisttest.moc"
