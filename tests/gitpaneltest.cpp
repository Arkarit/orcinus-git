/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitpanel.h"
#include "branchmenu.h"
#include "gitoperations.h"
#include "gitplugin.h"
#include "gitwindowextension.h"
#include "testrepository.h"

#include <Orcinus/PanelInfo>

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>

// The workbench panel and the branch menu.
class GitPanelTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void testContent();
    void testFollowsTheRepository();
    void testUpdatesByItself();
    void testKeepsCollapsedGroups();
    void testShowInView();
    void testOnlyReadsWhenVisible();
    void testPending();
    void testStates();
    void testAdd();
    void testIgnore();
    void testBranches();
    void testSwitchBranch();
    void testSwitchKeepsLocalChanges();
    void testCreateBranch();
    void testDeleteBranch();
    void testDeleteUnmergedBranch();

private:
    /// The texts of the groups and their files, as "group: file, file".
    static QStringList changes(GitPanel *panel);
    static QTreeWidgetItem *find(GitPanel *panel, const QString &path);
    static QAction *find(const QMenu &menu, const QString &text);

    std::unique_ptr<TestRepository> m_repo;
};

void GitPanelTest::initTestCase()
{
    isolateGit();
}

void GitPanelTest::init()
{
    m_repo = std::make_unique<TestRepository>();
    m_repo->write(QStringLiteral("a.txt"), "a\n");
    m_repo->write(QStringLiteral("sub/b.txt"), "b\n");
    m_repo->commitAll("start");
}

QStringList GitPanelTest::changes(GitPanel *panel)
{
    QStringList result;
    const auto *tree = panel->widget()->findChild<QTreeWidget *>(QStringLiteral("gitChanges"));
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        const QTreeWidgetItem *group = tree->topLevelItem(i);
        QStringList files;
        for (int j = 0; j < group->childCount(); ++j) {
            files.append(group->child(j)->text(0));
        }
        result.append(files.isEmpty() ? group->text(0) : group->text(0) + QStringLiteral(": ") + files.join(QStringLiteral(", ")));
    }
    return result;
}

QTreeWidgetItem *GitPanelTest::find(GitPanel *panel, const QString &path)
{
    const auto *tree = panel->widget()->findChild<QTreeWidget *>(QStringLiteral("gitChanges"));
    return tree->findItems(path, Qt::MatchExactly | Qt::MatchRecursive).value(0);
}

QAction *GitPanelTest::find(const QMenu &menu, const QString &text)
{
    const QList<QAction *> actions = menu.actions();
    for (QAction *action : actions) {
        if (action->text() == text) {
            return action;
        }
        if (action->menu()) {
            if (QAction *found = find(*action->menu(), text)) {
                return found;
            }
        }
    }
    return nullptr;
}

void GitPanelTest::testContent()
{
    m_repo->git("update-ref refs/remotes/origin/main HEAD");
    m_repo->git("config remote.origin.url /nowhere");
    m_repo->git("config remote.origin.fetch +refs/heads/*:refs/remotes/origin/*");
    m_repo->git("branch -q --set-upstream-to=origin/main main");
    m_repo->write(QStringLiteral("c.txt"), "c\n");
    m_repo->commitAll("second");
    m_repo->write(QStringLiteral("a.txt"), "staged\n");
    m_repo->git("add a.txt");
    m_repo->write(QStringLiteral("a.txt"), "later\n");
    QVERIFY(QFile::remove(m_repo->path(QStringLiteral("c.txt"))));
    m_repo->write(QStringLiteral("new/x.txt"), "x\n");

    FakeContext context;
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QVERIFY(updated.wait());
    QCOMPARE(changes(&panel), QStringList({QStringLiteral("Changes (2): a.txt, c.txt"), QStringLiteral("Not Added (1): new/")}));
    QCOMPARE(panel.widget()->findChild<QToolButton *>(QStringLiteral("gitBranch"))->text(), QStringLiteral("main"));
    QCOMPARE(panel.widget()->findChild<QLabel *>(QStringLiteral("gitUpstream"))->text(), QStringLiteral("↑1 ↓0"));
    const auto *commits = panel.widget()->findChild<QTreeWidget *>(QStringLiteral("gitCommits"));
    QCOMPARE(commits->topLevelItemCount(), 2);
    QCOMPARE(commits->topLevelItem(0)->text(0), QStringLiteral("second"));
}

void GitPanelTest::testFollowsTheRepository()
{
    const TestRepository other;
    other.write(QStringLiteral("o.txt"), "o\n");
    FakeContext context;
    GitWindowExtension extension(&context);
    QCOMPARE(extension.panels().size(), 1);
    QVERIFY(!extension.createPanel(QStringLiteral("unknown")));
    const std::unique_ptr<GitPanel> panel(qobject_cast<GitPanel *>(extension.createPanel(extension.panels().constFirst().id())));
    QVERIFY(panel);
    panel->activate();
    QSignalSpy updated(panel.get(), &GitPanel::updated);
    context.setUrl(QUrl::fromLocalFile(m_repo->path(QStringLiteral("sub"))));
    QVERIFY(updated.wait());
    QCOMPARE(changes(panel.get()), QStringList{QStringLiteral("No changes")});
    context.setUrl(QUrl::fromLocalFile(other.root()));
    QTRY_COMPARE(changes(panel.get()), QStringList{QStringLiteral("Not Added (1): o.txt")});
    context.setUrl(QUrl::fromLocalFile(QStringLiteral("/")));
    QCOMPARE(changes(panel.get()), QStringList());
}

void GitPanelTest::testUpdatesByItself()
{
    FakeContext context;
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QVERIFY(updated.wait());

    // Git in a terminal.
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->git("add a.txt");
    QTRY_COMPARE_WITH_TIMEOUT(changes(&panel), QStringList{QStringLiteral("Changes (1): a.txt")}, 10000);
    m_repo->git("commit -q -m second");
    QTRY_COMPARE_WITH_TIMEOUT(changes(&panel), QStringList{QStringLiteral("No changes")}, 10000);
    QCOMPARE(panel.widget()->findChild<QTreeWidget *>(QStringLiteral("gitCommits"))->topLevelItemCount(), 2);
    m_repo->git("switch -q -c feature/x");
    QTRY_COMPARE_WITH_TIMEOUT(panel.widget()->findChild<QToolButton *>(QStringLiteral("gitBranch"))->text(), QStringLiteral("feature/x"), 10000);

    // A changed file: the view reads the states again.
    m_repo->write(QStringLiteral("a.txt"), "again\n");
    GitPlugin plugin;
    QVERIFY(plugin.beginRetrieval(m_repo->root()));
    plugin.endRetrieval();
    QTRY_COMPARE(changes(&panel), QStringList{QStringLiteral("Changes (1): a.txt")});

    // And then it is quiet: reading the state does not cause another update.
    QTest::qWait(1500);
    updated.clear();
    QTest::qWait(1500);
    QCOMPARE(updated.size(), 0);
}

void GitPanelTest::testKeepsCollapsedGroups()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    FakeContext context;
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QVERIFY(updated.wait());
    auto *tree = panel.widget()->findChild<QTreeWidget *>(QStringLiteral("gitChanges"));
    tree->topLevelItem(1)->setExpanded(false);
    tree->setCurrentItem(tree->topLevelItem(0)->child(0));
    GitOperations::instance()->notifyChanged(m_repo->root(), QString());
    QVERIFY(updated.wait());
    QVERIFY(tree->topLevelItem(0)->isExpanded());
    QVERIFY(!tree->topLevelItem(1)->isExpanded());
    QVERIFY(tree->currentItem());
    QCOMPARE(tree->currentItem()->text(0), QStringLiteral("a.txt"));
}

void GitPanelTest::testShowInView()
{
    m_repo->write(QStringLiteral("sub/b.txt"), "changed\n");
    QVERIFY(QFile::remove(m_repo->path(QStringLiteral("a.txt"))));
    m_repo->write(QStringLiteral("gone/deep/x.txt"), "x\n");
    m_repo->git("add gone");
    QVERIFY(QDir(m_repo->path(QStringLiteral("gone"))).removeRecursively());

    // The view shows the repository through a link; it stays on that path.
    const QTemporaryDir elsewhere;
    const QString link = elsewhere.filePath(QStringLiteral("link"));
    QVERIFY(QFile::link(m_repo->root(), link));
    FakeContext context;
    context.setUrl(QUrl::fromLocalFile(link));
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), link);
    panel.activate();
    QVERIFY(updated.wait());
    auto *tree = panel.widget()->findChild<QTreeWidget *>(QStringLiteral("gitChanges"));

    Q_EMIT tree->itemActivated(find(&panel, QStringLiteral("sub/b.txt")), 0);
    QCOMPARE(context.url(), QUrl::fromLocalFile(link + QStringLiteral("/sub")));
    QCOMPARE(context.selected, QList<QUrl>{QUrl::fromLocalFile(link + QStringLiteral("/sub/b.txt"))});

    // Deleted, also with its folders: the nearest folder that exists.
    context.selected.clear();
    Q_EMIT tree->itemActivated(find(&panel, QStringLiteral("gone/deep/x.txt")), 0);
    QCOMPARE(context.url(), QUrl::fromLocalFile(link));
    QCOMPARE(context.selected, QList<QUrl>());
}

void GitPanelTest::testOnlyReadsWhenVisible()
{
    FakeContext context;
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), m_repo->root());
    GitOperations::instance()->notifyChanged(m_repo->root(), QString());
    QTest::qWait(600);
    QCOMPARE(updated.size(), 0);
    panel.activate();
    QVERIFY(updated.wait());
    panel.deactivate();
    updated.clear();
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->git("add a.txt");
    QTest::qWait(1000);
    QCOMPARE(updated.size(), 0);
}

void GitPanelTest::testPending()
{
    m_repo->git("switch -q -c topic");
    m_repo->write(QStringLiteral("a.txt"), "topic\n");
    m_repo->commitAll("topic");
    m_repo->git("switch -q main");
    m_repo->write(QStringLiteral("a.txt"), "main\n");
    m_repo->commitAll("main");
    m_repo->git("merge topic", true);
    FakeContext context;
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QVERIFY(updated.wait());
    QCOMPARE(changes(&panel), QStringList{QStringLiteral("Conflicts (1): a.txt")});
    const auto *pending = panel.widget()->findChild<QLabel *>(QStringLiteral("gitPending"));
    QVERIFY(!pending->isHidden());
    QVERIFY(pending->text().contains(QLatin1String("merge")));
}

void GitPanelTest::testStates()
{
    m_repo->write(QStringLiteral("c.txt"), "a text long enough to recognize the file\n");
    m_repo->commitAll("second");
    m_repo->git("mv c.txt d.txt");
    m_repo->git("rm -q a.txt");
    m_repo->write(QStringLiteral("sub/b.txt"), "changed\n");
    m_repo->write(QStringLiteral("e.txt"), "e\n");
    m_repo->git("add e.txt");
    FakeContext context;
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QVERIFY(updated.wait());
    QCOMPARE(changes(&panel), QStringList{QStringLiteral("Changes (4): a.txt, d.txt, e.txt, sub/b.txt")});
    QCOMPARE(find(&panel, QStringLiteral("a.txt"))->text(1), QStringLiteral("deleted"));
    QVERIFY(find(&panel, QStringLiteral("a.txt"))->font(0).strikeOut());
    QCOMPARE(find(&panel, QStringLiteral("d.txt"))->text(1), QStringLiteral("renamed"));
    QVERIFY(find(&panel, QStringLiteral("d.txt"))->toolTip(0).contains(QLatin1String("c.txt")));
    QCOMPARE(find(&panel, QStringLiteral("e.txt"))->text(1), QStringLiteral("added"));
    QCOMPARE(find(&panel, QStringLiteral("sub/b.txt"))->text(1), QString());
}

void GitPanelTest::testAdd()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("new/x.txt"), "x\n");
    m_repo->write(QStringLiteral(":[y]*.txt"), "y\n");
    FakeContext context;
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QVERIFY(updated.wait());
    find(&panel, QStringLiteral("a.txt"))->setSelected(true);
    QVERIFY(panel.newFileActions().isEmpty());
    find(&panel, QStringLiteral("new/"))->setSelected(true);
    find(&panel, QStringLiteral(":[y]*.txt"))->setSelected(true);
    const QList<QAction *> actions = panel.newFileActions();
    QCOMPARE(actions.size(), 2); // not of one type
    actions.constFirst()->trigger();
    QTRY_COMPARE(changes(&panel), QStringList{QStringLiteral("Changes (3): :[y]*.txt, a.txt, new/x.txt")});
    // The changed file was selected as well, but this is not about it.
    QVERIFY(m_repo->status().contains(QLatin1String(" M a.txt")));
}

void GitPanelTest::testIgnore()
{
    m_repo->write(QStringLiteral(".gitignore"), "*.o"); // without a line end
    m_repo->commitAll("second");
    const QStringList names{QStringLiteral("#1 [x]*?.txt"),
                            QStringLiteral("!y\\z.txt"),
                            QStringLiteral("Müller & Söhne"),
                            QStringLiteral("space at the end "),
                            QStringLiteral("folder/")};
    for (const QString &name : names) {
        m_repo->write(name.endsWith(QLatin1Char('/')) ? name + QStringLiteral("file") : name, "x\n");
    }
    m_repo->write(QStringLiteral("sub/folder/file"), "x\n");
    m_repo->write(QStringLiteral("#1 xx.txt"), "x\n"); // would match an unescaped pattern
    FakeContext context;
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QVERIFY(updated.wait());
    for (const QString &name : names) {
        QVERIFY2(find(&panel, name), qPrintable(name));
        find(&panel, name)->setSelected(true);
    }
    QAction *ignore = panel.newFileActions().at(1);
    ignore->trigger();
    QTRY_COMPARE(changes(&panel), QStringList({QStringLiteral("Changes (1): .gitignore"), QStringLiteral("Not Added (2): #1 xx.txt, sub/folder/")}));
    QVERIFY(m_repo->read(QStringLiteral(".gitignore")).startsWith("*.o\n/"));

    // All files of the type; a pattern that is there already is not added again.
    find(&panel, QStringLiteral("#1 xx.txt"))->setSelected(true);
    find(&panel, QStringLiteral("sub/folder/"))->setSelected(false);
    QAction *ignoreType = panel.newFileActions().value(2);
    QVERIFY(ignoreType);
    QVERIFY(ignoreType->text().contains(QLatin1String("*.txt")));
    ignoreType->trigger();
    QTRY_COMPARE(changes(&panel), QStringList({QStringLiteral("Changes (1): .gitignore"), QStringLiteral("Not Added (1): sub/folder/")}));
    const QByteArray content = m_repo->read(QStringLiteral(".gitignore"));
    QVERIFY(content.endsWith("\n*.txt\n"));
    QCOMPARE(GitRepository(m_repo->root()).ignore({QStringLiteral("*.txt")}), QString());
    QCOMPARE(m_repo->read(QStringLiteral(".gitignore")), content);
}

void GitPanelTest::testBranches()
{
    m_repo->git("branch with&ampersand");
    m_repo->git("remote add origin /nowhere");
    m_repo->git("update-ref refs/remotes/origin/main HEAD");
    m_repo->git("update-ref refs/remotes/origin/feature/y HEAD");
    m_repo->git("symbolic-ref refs/remotes/origin/HEAD refs/remotes/origin/main");
    const QList<GitRepository::Branch> branches = GitRepository(m_repo->root()).branches();
    QStringList names;
    for (const GitRepository::Branch &branch : branches) {
        names.append(branch.name + (branch.current ? QStringLiteral("*") : QString())
                     + (branch.remote ? QStringLiteral(" -> ") + branch.localName : QString()));
    }
    names.sort();
    // Not origin/HEAD, and not origin/main, which is there locally.
    QCOMPARE(names, QStringList({QStringLiteral("main*"), QStringLiteral("origin/feature/y -> feature/y"), QStringLiteral("with&ampersand")}));

    BranchMenu menu;
    menu.setRoot(m_repo->root());
    menu.populate();
    menu.populate(); // not everything twice
    QVERIFY(find(menu, QStringLiteral("main"))->isChecked());
    QVERIFY(find(menu, QStringLiteral("with&&ampersand")));
    QVERIFY(find(menu, QStringLiteral("origin/feature/y")));
    QCOMPARE(menu.findChildren<QMenu *>().size(), 2);

    const GitRepository repository(m_repo->root());
    QVERIFY(repository.isValidBranchName(QStringLiteral("feature/z")));
    QVERIFY(!repository.isValidBranchName(QStringLiteral("with space")));
    QVERIFY(!repository.isValidBranchName(QStringLiteral("-x")));
    QVERIFY(!repository.isValidBranchName(QStringLiteral("@{-1}")));
}

void GitPanelTest::testSwitchBranch()
{
    m_repo->git("branch topic");
    BranchMenu menu;
    menu.setRoot(m_repo->root());
    menu.populate();
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    find(menu, QStringLiteral("topic"))->trigger();
    QVERIFY(changed.wait());
    QCOMPARE(m_repo->git("branch --show-current"), QStringLiteral("topic"));
    QVERIFY(changed.at(0).at(1).toString().contains(QLatin1String("topic")));
}

void GitPanelTest::testSwitchKeepsLocalChanges()
{
    m_repo->git("switch -q -c topic");
    m_repo->write(QStringLiteral("a.txt"), "topic\n");
    m_repo->commitAll("topic");
    m_repo->git("switch -q main");
    m_repo->write(QStringLiteral("a.txt"), "not committed\n");
    BranchMenu menu;
    menu.setRoot(m_repo->root());
    menu.populate();
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    // The submenu to delete branches has the same names: the first one switches.
    find(menu, QStringLiteral("topic"))->trigger();
    QVERIFY(changed.wait());
    QCOMPARE(m_repo->git("branch --show-current"), QStringLiteral("main"));
    QCOMPARE(m_repo->read(QStringLiteral("a.txt")), QByteArray("not committed\n"));
    const QWidgetList widgets = QApplication::topLevelWidgets();
    bool shown = false;
    for (QWidget *widget : widgets) {
        if (widget->objectName() == QLatin1String("gitErrorBox")) {
            shown = qobject_cast<QMessageBox *>(widget)->informativeText().contains(QLatin1String("a.txt"));
            delete widget;
        }
    }
    QVERIFY(shown);
}

void GitPanelTest::testCreateBranch()
{
    BranchMenu menu;
    menu.setRoot(m_repo->root());
    menu.populate();
    bool refused = false;
    QTimer::singleShot(0, this, [&refused]() {
        QWidget *dialog = QApplication::activeModalWidget();
        QVERIFY(dialog);
        auto *name = dialog->findChild<QLineEdit *>();
        auto *create = qobject_cast<QDialog *>(dialog)->findChild<QPushButton *>();
        name->setText(QStringLiteral("not valid"));
        refused = !create->isEnabled();
        name->setText(QStringLiteral("feature/new"));
        create->click();
    });
    QSignalSpy changed(GitOperations::instance(), &GitOperations::repositoryChanged);
    find(menu, QStringLiteral("&New Branch…"))->trigger();
    QVERIFY(refused);
    QVERIFY(changed.wait());
    QCOMPARE(m_repo->git("branch --show-current"), QStringLiteral("feature/new"));
}

void GitPanelTest::testDeleteBranch()
{
    m_repo->git("branch topic");
    BranchMenu menu;
    menu.setRoot(m_repo->root());
    menu.populate();
    QMenu *deleteMenu = find(menu, QStringLiteral("&Delete Branch"))->menu();
    QCOMPARE(deleteMenu->actions().size(), 1); // not the current branch

    QTimer::singleShot(0, this, []() {
        qobject_cast<QMessageBox *>(QApplication::activeModalWidget())->button(QMessageBox::Cancel)->click();
    });
    deleteMenu->actions().at(0)->trigger();
    QCOMPARE(m_repo->git("branch --list topic"), QStringLiteral("topic"));

    QTimer::singleShot(0, this, []() {
        QApplication::activeModalWidget()->findChild<QPushButton *>(QStringLiteral("gitDeleteButton"))->click();
    });
    deleteMenu->actions().at(0)->trigger();
    QCOMPARE(m_repo->git("branch --list topic"), QString());
}

void GitPanelTest::testDeleteUnmergedBranch()
{
    m_repo->git("switch -q -c topic");
    m_repo->write(QStringLiteral("a.txt"), "topic\n");
    m_repo->commitAll("topic");
    m_repo->git("switch -q main");
    BranchMenu menu;
    menu.setRoot(m_repo->root());
    menu.populate();
    QMenu *deleteMenu = find(menu, QStringLiteral("&Delete Branch"))->menu();

    // Delete, but not when it turns out that commits would be lost.
    int questions = 0;
    const auto answer = [this, &questions](bool second) {
        QTimer::singleShot(0, this, [this, &questions, second]() {
            ++questions;
            QTimer::singleShot(0, this, [&questions, second]() {
                ++questions;
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                (second ? box->findChild<QPushButton *>(QStringLiteral("gitDeleteButton")) : box->button(QMessageBox::Cancel))->click();
            });
            QApplication::activeModalWidget()->findChild<QPushButton *>(QStringLiteral("gitDeleteButton"))->click();
        });
    };
    answer(false);
    deleteMenu->actions().at(0)->trigger();
    QCOMPARE(questions, 2);
    QCOMPARE(m_repo->git("branch --list topic"), QStringLiteral("topic"));

    answer(true);
    deleteMenu->actions().at(0)->trigger();
    QCOMPARE(questions, 4);
    QCOMPARE(m_repo->git("branch --list topic"), QString());
}

QTEST_MAIN(GitPanelTest)

#include "gitpaneltest.moc"
