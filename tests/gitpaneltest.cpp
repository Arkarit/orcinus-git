/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitpanel.h"
#include "branchmenu.h"
#include "commitdialog.h"
#include "commitdraft.h"
#include "gitfilelist.h"
#include "gitoperations.h"
#include "gitplugin.h"
#include "gitsettings.h"
#include "gitwindowextension.h"
#include "testrepository.h"

#include <Orcinus/PanelInfo>

#include <KMessageWidget>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSplitter>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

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
    void testLinkToView();
    void testLinkFromView();
    void testOnlyReadsWhenVisible();
    void testPending();
    void testStates();
    void testAdd();
    void testIgnore();
    void testIgnoreFolder();
    void testCommit();
    void testCheckLinks();
    void testPushedCommit();
    void testReadsAgainWhenFocused();
    void testSuggestMessage();
    void testStartCommit();
    void testFailedCommitAsksTheAi();
    void testSections();
    void testWide();
    void testCollapsedSectionsGiveRoom();
    void testDragging();
    void testBranches();
    void testSwitchBranch();
    void testSwitchSaysSoInThePanel();
    void testSwitchKeepsLocalChanges();
    void testCreateBranch();
    void testDeleteBranch();
    void testDeleteUnmergedBranch();

private:
    /// The texts of the groups and their files, as "group: file, file".
    static QStringList changes(GitPanel *panel);
    static GitFileList *files(GitPanel *panel);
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
    const GitFileModel *model = files(panel)->files();
    for (int i = 0; i < model->rowCount(); ++i) {
        const QModelIndex group = model->index(i, 0);
        QStringList paths;
        for (int j = 0; j < model->rowCount(group); ++j) {
            paths.append(model->index(j, 0, group).data().toString());
        }
        result.append(group.data().toString() + QStringLiteral(": ") + paths.join(QStringLiteral(", ")));
    }
    return result;
}

GitFileList *GitPanelTest::files(GitPanel *panel)
{
    return panel->widget()->findChild<GitFileList *>(QStringLiteral("gitChanges"));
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
    QCOMPARE(changes(&panel), QStringList({QStringLiteral("Modified Files (2): a.txt, c.txt"), QStringLiteral("Untracked Files (1): new/x.txt")}));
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
    QCOMPARE(changes(panel.get()), QStringList());
    context.setUrl(QUrl::fromLocalFile(other.root()));
    QTRY_COMPARE(changes(panel.get()), QStringList{QStringLiteral("Untracked Files (1): o.txt")});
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
    QTRY_COMPARE_WITH_TIMEOUT(changes(&panel), QStringList{QStringLiteral("Modified Files (1): a.txt")}, 10000);
    m_repo->git("commit -q -m second");
    QTRY_COMPARE_WITH_TIMEOUT(changes(&panel), QStringList(), 10000);
    QCOMPARE(panel.widget()->findChild<QTreeWidget *>(QStringLiteral("gitCommits"))->topLevelItemCount(), 2);
    m_repo->git("switch -q -c feature/x");
    QTRY_COMPARE_WITH_TIMEOUT(panel.widget()->findChild<QToolButton *>(QStringLiteral("gitBranch"))->text(), QStringLiteral("feature/x"), 10000);

    // A changed file: the view reads the states again.
    m_repo->write(QStringLiteral("a.txt"), "again\n");
    GitPlugin plugin;
    QVERIFY(plugin.beginRetrieval(m_repo->root()));
    plugin.endRetrieval();
    QTRY_COMPARE(changes(&panel), QStringList{QStringLiteral("Modified Files (1): a.txt")});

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
    GitFileList *list = files(&panel);
    const auto group = [list](int row) {
        return list->model()->index(row, 0);
    };
    list->setExpanded(group(1), false);
    list->setCurrentPath(QStringLiteral("a.txt"));
    GitOperations::instance()->notifyChanged(m_repo->root(), QString());
    QVERIFY(updated.wait());
    QVERIFY(list->isExpanded(group(0)));
    QVERIFY(!list->isExpanded(group(1)));
    QCOMPARE(list->currentPath(), QStringLiteral("a.txt"));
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

    Q_EMIT files(&panel)->showInViewRequested(QStringLiteral("sub/b.txt"));
    QCOMPARE(context.url(), QUrl::fromLocalFile(link + QStringLiteral("/sub")));
    QCOMPARE(context.selected, QList<QUrl>{QUrl::fromLocalFile(link + QStringLiteral("/sub/b.txt"))});

    // Deleted, also with its folders: the nearest folder that exists.
    context.selected.clear();
    Q_EMIT files(&panel)->showInViewRequested(QStringLiteral("gone/deep/x.txt"));
    QCOMPARE(context.url(), QUrl::fromLocalFile(link));
    QCOMPARE(context.selected, QList<QUrl>());
}

// Orcinus #41
void GitPanelTest::testLinkToView()
{
    m_repo->write(QStringLiteral("c.txt"), "c\n");
    m_repo->commitAll("second");
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("sub/b.txt"), "changed\n");
    QVERIFY(QFile::remove(m_repo->path(QStringLiteral("c.txt"))));
    const auto url = [this](const QString &name) {
        return QUrl::fromLocalFile(m_repo->path(name));
    };
    const QUrl a = url(QStringLiteral("a.txt"));
    const QUrl b = url(QStringLiteral("sub/b.txt"));
    FakeContext context;
    context.setUrl(QUrl::fromLocalFile(m_repo->root()));
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QVERIFY(updated.wait());
    GitFileList *list = files(&panel);
    const auto select = [list](const QStringList &paths, const QString &current) {
        list->setCurrentPath(current);
        list->setSelectedPaths(paths);
    };

    // Expand is the default. Deleted files are left out, the current one is the first.
    QCOMPARE(GitSettings::instance()->linkFiles(), GitSettings::LinkFiles::Expand);
    select(list->files()->paths(), QStringLiteral("sub/b.txt"));
    QTRY_COMPARE(context.revealed, QList<QUrl>({b, a}));
    QCOMPARE(context.lastReveal, Orcinus::WindowContext::Reveal::Expand);
    // The view shows a part of it, e.g. of one folder only: the panel keeps its selection.
    Q_EMIT context.selectionChanged({a});
    QCOMPARE(list->selectedPaths().size(), 3);

    GitSettings::instance()->setLinkFiles(GitSettings::LinkFiles::ExpandAndCollapse);
    select({QStringLiteral("a.txt")}, QStringLiteral("a.txt"));
    QTRY_COMPARE(context.revealed, QList<QUrl>({a}));
    QCOMPARE(context.lastReveal, Orcinus::WindowContext::Reveal::ExpandAndCollapse);

    // The view is in a subfolder, e.g. after "Go to Folder": it goes back to the top first.
    context.setUrl(url(QStringLiteral("sub")));
    select({QStringLiteral("a.txt")}, QStringLiteral("a.txt"));
    QTRY_COMPARE(context.url(), QUrl::fromLocalFile(m_repo->root()));
    QCOMPARE(context.revealed, QList<QUrl>({a}));
    // A file below the view: it stays where it is.
    context.setUrl(url(QStringLiteral("sub")));
    select({QStringLiteral("sub/b.txt")}, QStringLiteral("sub/b.txt"));
    QTRY_COMPARE(context.revealed, QList<QUrl>({b}));
    QCOMPARE(context.url(), url(QStringLiteral("sub")));
    context.setUrl(QUrl::fromLocalFile(m_repo->root()));

    // Nothing to show for a deleted file.
    context.revealed.clear();
    select({QStringLiteral("c.txt")}, QStringLiteral("c.txt"));
    QTest::qWait(250);
    QCOMPARE(context.revealed, QList<QUrl>());

    GitSettings::instance()->setLinkFiles(GitSettings::LinkFiles::Folder);
    select({QStringLiteral("a.txt"), QStringLiteral("sub/b.txt")}, QStringLiteral("sub/b.txt"));
    QTRY_COMPARE(context.url(), url(QStringLiteral("sub")));
    QCOMPARE(context.selected, QList<QUrl>({b}));
    QCOMPARE(context.revealed, QList<QUrl>());

    // The button switches it off, and on again as it was. The check boxes never change.
    auto *button = panel.widget()->findChild<QToolButton *>(QStringLiteral("gitLink"));
    QVERIFY(button->isChecked());
    button->click();
    QCOMPARE(GitSettings::instance()->linkFiles(), GitSettings::LinkFiles::No);
    select({QStringLiteral("a.txt")}, QStringLiteral("a.txt"));
    QTest::qWait(250);
    QCOMPARE(context.selected, QList<QUrl>({b}));
    button->click();
    QCOMPARE(GitSettings::instance()->linkFiles(), GitSettings::LinkFiles::Folder);
    for (const QString &path : list->files()->paths()) {
        QCOMPARE(list->files()->checkState(path), Qt::Checked);
    }
    GitSettings::instance()->setLinkFiles(GitSettings::LinkFiles::Expand);
}

void GitPanelTest::testLinkFromView()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("sub/b.txt"), "changed\n");
    m_repo->write(QStringLiteral("c.txt"), "c\n");
    m_repo->git("add c.txt");
    m_repo->git("commit -q -m c c.txt");
    // Through a link, as the view shows it.
    const QTemporaryDir elsewhere;
    const QString link = elsewhere.filePath(QStringLiteral("link"));
    QVERIFY(QFile::link(m_repo->root(), link));
    const auto url = [&link](const QString &name) {
        return QUrl::fromLocalFile(link + QLatin1Char('/') + name);
    };
    FakeContext context;
    context.setUrl(QUrl::fromLocalFile(link));
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), link);
    panel.activate();
    QVERIFY(updated.wait());
    GitFileList *list = files(&panel);

    const auto selectInView = [&context](const QList<QUrl> &urls) {
        context.selected = urls;
        Q_EMIT context.selectionChanged(urls);
    };
    selectInView({url(QStringLiteral("sub/b.txt"))});
    QCOMPARE(list->selectedPaths(), QStringList{QStringLiteral("sub/b.txt")});
    QCOMPARE(list->currentPath(), QStringLiteral("sub/b.txt"));
    selectInView({url(QStringLiteral("c.txt")), url(QStringLiteral("a.txt")), url(QStringLiteral("sub/b.txt"))});
    QCOMPARE(list->selectedPaths(), QStringList({QStringLiteral("a.txt"), QStringLiteral("sub/b.txt")}));
    // An unchanged file, or nothing: the list stays.
    selectInView({url(QStringLiteral("c.txt"))});
    selectInView({});
    QCOMPARE(list->selectedPaths().size(), 2);
    // It does not go back to the view.
    QTest::qWait(250);
    QCOMPARE(context.revealed, QList<QUrl>());

    // While the view goes to what the panel asked for, it may select something else on the way,
    // e.g. the folder it comes from. That does not come back to the panel, nor does the answer.
    list->setCurrentPath(QStringLiteral("a.txt"));
    list->setSelectedPaths({QStringLiteral("a.txt"), QStringLiteral("sub/b.txt")});
    QTRY_COMPARE(context.revealed.size(), 2);
    selectInView({url(QStringLiteral("sub"))});
    selectInView({url(QStringLiteral("c.txt")), url(QStringLiteral("a.txt"))});
    QCOMPARE(list->selectedPaths(), QStringList({QStringLiteral("a.txt"), QStringLiteral("sub/b.txt")}));
    // The answer has come: what the user selects in the view counts again.
    selectInView({url(QStringLiteral("a.txt")), url(QStringLiteral("sub/b.txt"))});
    QCOMPARE(list->selectedPaths(), QStringList({QStringLiteral("a.txt"), QStringLiteral("sub/b.txt")}));
    selectInView({url(QStringLiteral("sub/b.txt"))});
    QCOMPARE(list->selectedPaths(), QStringList{QStringLiteral("sub/b.txt")});

    // The same selection once more, e.g. because a folder was expanded, is no new one.
    selectInView({url(QStringLiteral("a.txt"))});
    list->setSelectedPaths({QStringLiteral("sub/b.txt")});
    Q_EMIT context.selectionChanged({url(QStringLiteral("a.txt"))});
    QCOMPARE(list->selectedPaths(), QStringList{QStringLiteral("sub/b.txt")});

    GitSettings::instance()->setLinkFiles(GitSettings::LinkFiles::No);
    selectInView({url(QStringLiteral("a.txt")), url(QStringLiteral("c.txt"))});
    QCOMPARE(list->selectedPaths(), QStringList{QStringLiteral("sub/b.txt")});
    GitSettings::instance()->setLinkFiles(GitSettings::LinkFiles::Expand);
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
    const auto *pending = panel.widget()->findChild<KMessageWidget *>(QStringLiteral("gitPending"));
    QVERIFY(!pending->isHidden());
    QCOMPARE(pending->text(), QStringLiteral("Merging topic into main. Resolve the conflicts, then commit."));

    // Abort Merge, after a question.
    QAction *abort = pending->findChild<QAction *>(QStringLiteral("gitAbortPending"));
    QVERIFY(abort && abort->isVisible());
    QTimer answerer;
    connect(&answerer, &QTimer::timeout, this, []() {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            const QList<QAbstractButton *> buttons = box->buttons();
            for (QAbstractButton *button : buttons) {
                if (button->text() == QLatin1String("Abort Merge")) {
                    button->click();
                }
            }
        }
    });
    answerer.start(20);
    abort->trigger();
    QCOMPARE(GitRepository(m_repo->root()).pending(), GitRepository::Pending::None);
    QCOMPARE(m_repo->status(), QString());
    QTRY_VERIFY(pending->isHidden());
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
    QCOMPARE(changes(&panel), QStringList{QStringLiteral("Modified Files (4): a.txt, d.txt, e.txt, sub/b.txt")});
    const GitFileModel *model = files(&panel)->files();
    const auto state = [model](const QString &path) {
        return model->indexOf(path).siblingAtColumn(GitFileModel::StatusColumn).data().toString();
    };
    QCOMPARE(state(QStringLiteral("a.txt")), QStringLiteral("Deleted"));
    QVERIFY(model->indexOf(QStringLiteral("a.txt")).data(Qt::FontRole).value<QFont>().strikeOut());
    QCOMPARE(state(QStringLiteral("d.txt")), QStringLiteral("Renamed"));
    QVERIFY(model->indexOf(QStringLiteral("d.txt")).data(Qt::ToolTipRole).toString().contains(QLatin1String("c.txt")));
    QCOMPARE(state(QStringLiteral("e.txt")), QStringLiteral("Added"));
    QCOMPARE(state(QStringLiteral("sub/b.txt")), QStringLiteral("Modified"));
}

void GitPanelTest::testAdd()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("new/x.md"), "x\n");
    m_repo->write(QStringLiteral(":[y]*.txt"), "y\n");
    FakeContext context;
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QVERIFY(updated.wait());
    const QStringList newFiles{QStringLiteral("new/x.md"), QStringLiteral(":[y]*.txt")};
    QMenu mixed;
    files(&panel)->setSelectedPaths(newFiles + QStringList{QStringLiteral("a.txt")});
    files(&panel)->fillContextMenu(&mixed);
    QVERIFY(!find(mixed, QStringLiteral("Add")));
    QMenu menu;
    files(&panel)->setSelectedPaths(newFiles);
    files(&panel)->fillContextMenu(&menu);
    QVERIFY(!find(menu, QStringLiteral("Ignore All *.txt"))); // not of one type
    find(menu, QStringLiteral("Add"))->trigger();
    QTRY_COMPARE(changes(&panel), QStringList{QStringLiteral("Modified Files (3): :[y]*.txt, a.txt, new/x.md")});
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
                            QStringLiteral("folder/file")};
    for (const QString &name : names) {
        m_repo->write(name, "x\n");
    }
    m_repo->write(QStringLiteral("sub/folder/file"), "x\n");
    m_repo->write(QStringLiteral("#1 xx.txt"), "x\n"); // would match an unescaped pattern
    FakeContext context;
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QVERIFY(updated.wait());
    files(&panel)->setSelectedPaths(names);
    QCOMPARE(files(&panel)->selectedPaths().size(), names.size());
    QMenu menu;
    files(&panel)->fillContextMenu(&menu);
    find(menu, QStringLiteral("Ignore"))->trigger();
    QTRY_COMPARE(changes(&panel),
                 QStringList({QStringLiteral("Modified Files (1): .gitignore"), QStringLiteral("Untracked Files (2): #1 xx.txt, sub/folder/file")}));
    QVERIFY(m_repo->read(QStringLiteral(".gitignore")).startsWith("*.o\n/"));

    // All files of the type; a pattern that is there already is not added again.
    files(&panel)->setSelectedPaths({QStringLiteral("#1 xx.txt")});
    QMenu typeMenu;
    files(&panel)->fillContextMenu(&typeMenu);
    QAction *ignoreType = find(typeMenu, QStringLiteral("Ignore All *.txt"));
    QVERIFY(ignoreType);
    ignoreType->trigger();
    QTRY_COMPARE(changes(&panel), QStringList({QStringLiteral("Modified Files (1): .gitignore"), QStringLiteral("Untracked Files (1): sub/folder/file")}));
    const QByteArray content = m_repo->read(QStringLiteral(".gitignore"));
    QVERIFY(content.endsWith("\n*.txt\n"));
    QCOMPARE(GitRepository(m_repo->root()).ignore({QStringLiteral("*.txt")}), QString());
    QCOMPARE(m_repo->read(QStringLiteral(".gitignore")), content);
}

void GitPanelTest::testIgnoreFolder()
{
    for (const QString &name :
         {QStringLiteral("sub/build/deep/a.o"), QStringLiteral("sub/build/b.o"), QStringLiteral("new.txt"), QStringLiteral("sub/c.txt")}) {
        m_repo->write(name, "x\n");
    }
    const GitRepository repository(m_repo->root());
    QCOMPARE(repository.newFolderOf(QStringLiteral("sub/build/deep/a.o")), QStringLiteral("sub/build/"));
    QCOMPARE(repository.newFolderOf(QStringLiteral("sub/c.txt")), QString());
    QCOMPARE(repository.newFolderOf(QStringLiteral("new.txt")), QString());

    FakeContext context;
    GitPanel panel(&context, {});
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QTRY_COMPARE(changes(&panel).size(), 1);
    files(&panel)->setSelectedPaths({QStringLiteral("sub/build/b.o"), QStringLiteral("new.txt")});
    QMenu mixed;
    files(&panel)->fillContextMenu(&mixed);
    QVERIFY(!find(mixed, QStringLiteral("Ignore Folder sub/build/")));
    files(&panel)->setSelectedPaths({QStringLiteral("sub/build/b.o")});
    QMenu menu;
    files(&panel)->fillContextMenu(&menu);
    QAction *ignore = find(menu, QStringLiteral("Ignore Folder sub/build/"));
    QVERIFY(ignore);
    ignore->trigger();
    QTRY_COMPARE(changes(&panel), QStringList{QStringLiteral("Untracked Files (3): .gitignore, new.txt, sub/c.txt")});
}

void GitPanelTest::testCommit()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("sub/b.txt"), "changed\n");
    FakeContext context;
    GitPanel panel(&context, {});
    panel.widget()->resize(330, 800);
    panel.widget()->show();
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QTRY_COMPARE(files(&panel)->files()->checkState(QStringLiteral("sub/b.txt")), Qt::Checked);
    const auto *note = panel.widget()->findChild<QLabel *>(QStringLiteral("gitCommitToggleNote"));
    QTRY_VERIFY(note->toolTip().contains(QStringLiteral("2 of 2 files, +2 −2")));
    files(&panel)->setCurrentPath(QStringLiteral("sub/b.txt"));
    QTest::keyClick(files(&panel), Qt::Key_Space);
    QVERIFY(note->toolTip().contains(QLatin1String("1 of 2 files")));
    auto *message = panel.widget()->findChild<QPlainTextEdit *>(QStringLiteral("gitCommitMessage"));
    auto *commit = panel.widget()->findChild<QToolButton *>(QStringLiteral("gitCommitButton"));
    QVERIFY(!commit->isEnabled());
    QCOMPARE(commit->menu()->actions().size(), 2); // without "Commit and Stay"
    QTest::keyClicks(message, QStringLiteral("From the panel"));
    QVERIFY(commit->isEnabled());
    commit->click();
    QTRY_COMPARE(changes(&panel), QStringList{QStringLiteral("Modified Files (1): sub/b.txt")});
    QCOMPARE(m_repo->git("log -1 --format=%s"), QStringLiteral("From the panel"));
    QCOMPARE(message->toPlainText(), QString());
    QVERIFY(!panel.widget()->findChild<QLabel *>(QStringLiteral("gitCommitDone"))->isHidden());
}

void GitPanelTest::testCheckLinks()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("new.txt"), "new\n");
    FakeContext context;
    GitPanel panel(&context, {});
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QTRY_COMPARE(changes(&panel).size(), 2);

    CommitDialog dialog(m_repo->root());
    auto *links = panel.widget()->findChild<QLabel *>(QStringLiteral("gitCommitCheck"));
    QVERIFY(links);
    Q_EMIT links->linkActivated(QStringLiteral("new"));
    QCOMPARE(dialog.draft()->checkedPaths(), QStringList{QStringLiteral("new.txt")});
    QCOMPARE(files(&panel)->files()->checkState(QStringLiteral("new.txt")), Qt::Checked);
    Q_EMIT links->linkActivated(QStringLiteral("none"));
    QVERIFY(dialog.draft()->checkedPaths().isEmpty());
}

void GitPanelTest::testPushedCommit()
{
    m_repo->git("remote add origin /nowhere");
    m_repo->git("update-ref refs/remotes/origin/main HEAD");
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    FakeContext context;
    GitPanel panel(&context, {});
    panel.widget()->resize(330, 800);
    panel.widget()->show();
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QTRY_COMPARE(changes(&panel), QStringList{QStringLiteral("Modified Files (1): a.txt")});
    QTest::keyClicks(panel.widget()->findChild<QPlainTextEdit *>(QStringLiteral("gitCommitMessage")), QStringLiteral("To push"));
    panel.widget()->findChild<QToolButton *>(QStringLiteral("gitCommitButton"))->click();
    const auto *done = panel.widget()->findChild<QLabel *>(QStringLiteral("gitCommitDone"));
    QTRY_VERIFY(!done->isHidden());

    // Pushed, e.g. in a terminal: nothing left to push.
    m_repo->git("update-ref refs/remotes/origin/main HEAD");
    QTRY_VERIFY_WITH_TIMEOUT(done->isHidden(), 10000);
}

void GitPanelTest::testReadsAgainWhenFocused()
{
    FakeContext context;
    GitPanel panel(&context, {});
    // The panel next to something else of the window, as in Orcinus.
    QWidget window;
    auto *layout = new QVBoxLayout(&window);
    auto *elsewhere = new QLineEdit;
    layout->addWidget(elsewhere);
    layout->addWidget(panel.widget());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    elsewhere->setFocus();
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QTRY_COMPARE(changes(&panel), QStringList());
    QTest::qWait(500);

    // Changed while Orcinus stays active, e.g. by its AI agent: nothing else notices it.
    m_repo->write(QStringLiteral("sub/b.txt"), "changed\n");
    QTest::qWait(500);
    QCOMPARE(changes(&panel), QStringList());
    files(&panel)->setFocus();
    QTRY_COMPARE(changes(&panel), QStringList{QStringLiteral("Modified Files (1): sub/b.txt")});
    layout->removeWidget(panel.widget());
    panel.widget()->setParent(nullptr); // the panel deletes it
}

void GitPanelTest::testSuggestMessage()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    // Without an AI panel in the window: no button.
    {
        FakeContext context;
        GitPanel panel(&context, {});
        QVERIFY(!panel.widget()->findChild<QToolButton *>(QStringLiteral("gitCommitSuggest"))->isVisibleTo(panel.widget()));
    }
    QWidget window;
    FakeContext context;
    context.mainWindow = &window;
    GitWindowExtension extension(&context);
    GitPanel panel(&context, {});
    QSignalSpy updated(&panel, &GitPanel::updated);
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QVERIFY(updated.wait());
    auto *suggest = panel.widget()->findChild<QToolButton *>(QStringLiteral("gitCommitSuggest"));
    QVERIFY(suggest->isVisibleTo(panel.widget()));
    QTRY_VERIFY(suggest->isEnabled());
    suggest->click();
    QCOMPARE(context.aiPrompts.size(), 1);
    QVERIFY2(context.aiPrompts.constFirst().contains(m_repo->root()), qPrintable(context.aiPrompts.constFirst()));
    QVERIFY(context.aiPrompts.constFirst().contains(QLatin1String("a.txt")));
    QVERIFY(context.aiPrompts.constFirst().contains(QLatin1String("Do not commit")));
}

void GitPanelTest::testFailedCommitAsksTheAi()
{
    m_repo->write(QStringLiteral(".git/hooks/pre-commit"), "#!/bin/sh\necho 'please format your files' >&2\nexit 1\n");
    QFile::setPermissions(m_repo->path(QStringLiteral(".git/hooks/pre-commit")), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    QWidget window;
    FakeContext context;
    context.mainWindow = &window;
    GitWindowExtension extension(&context);
    // Two forms of the same repository share its draft; only the one used asks.
    GitPanel panel(&context, {});
    GitPanel other(&context, {});
    for (GitPanel *each : {&panel, &other}) {
        each->setRepository(m_repo->root(), m_repo->root());
        each->activate();
    }
    auto *commit = panel.widget()->findChild<QToolButton *>(QStringLiteral("gitCommitButton"));
    auto *problem = panel.widget()->findChild<KMessageWidget *>(QStringLiteral("gitCommitProblem"));
    QVERIFY(problem);
    QTRY_COMPARE(files(&panel)->files()->checkState(QStringLiteral("a.txt")), Qt::Checked);
    QTest::keyClicks(panel.widget()->findChild<QPlainTextEdit *>(QStringLiteral("gitCommitMessage")), QStringLiteral("Change a"));
    QVERIFY(commit->isEnabled());
    commit->click();

    // In red, and in the AI assistant's input field (not sent: askAi() never sends).
    QTRY_VERIFY(problem->isVisibleTo(panel.widget()));
    QCOMPARE(problem->messageType(), KMessageWidget::Error);
    QVERIFY2(problem->text().contains(QLatin1String("please format your files")), qPrintable(problem->text()));
    QTRY_COMPARE(context.aiPrompts.size(), 1);
    QVERIFY2(context.aiPrompts.constFirst().contains(QLatin1String("please format your files")), qPrintable(context.aiPrompts.constFirst()));
    QVERIFY(context.aiPrompts.constFirst().contains(m_repo->root()));
    QCOMPARE(m_repo->git("log -1 --format=%s"), QStringLiteral("start"));

    // A successful commit does not ask, and the error goes.
    QFile::remove(m_repo->path(QStringLiteral(".git/hooks/pre-commit")));
    QTRY_VERIFY(commit->isEnabled());
    commit->click();
    QTRY_COMPARE(m_repo->git("log -1 --format=%s"), QStringLiteral("Change a"));
    QCOMPARE(context.aiPrompts.size(), 1);
    QTRY_VERIFY(problem->isHidden());
}

void GitPanelTest::testStartCommit()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    m_repo->write(QStringLiteral("sub/b.txt"), "changed\n");
    QMainWindow window;
    FakeContext context;
    context.mainWindow = &window;
    context.setUrl(QUrl::fromLocalFile(m_repo->root()));
    GitWindowExtension extension(&context);
    const auto commitWindow = []() -> CommitDialog * {
        const QWidgetList widgets = QApplication::topLevelWidgets();
        for (QWidget *widget : widgets) {
            if (auto *dialog = qobject_cast<CommitDialog *>(widget); dialog && dialog->isVisible()) {
                return dialog;
            }
        }
        return nullptr;
    };
    // Without the panel: the window.
    GitWindowExtension::startCommit(m_repo->root(), &window);
    QVERIFY(commitWindow());
    commitWindow()->close();
    QTRY_VERIFY(!commitWindow());

    const std::unique_ptr<GitPanel> panel(qobject_cast<GitPanel *>(extension.createPanel(QStringLiteral("workbench"))));
    window.setCentralWidget(panel->widget());
    window.resize(330, 800);
    window.show();
    panel->activate();
    QTRY_COMPARE(changes(panel.get()).size(), 1);
    auto *toggle = panel->widget()->findChild<QToolButton *>(QStringLiteral("gitCommitToggle"));
    toggle->setChecked(false);
    GitWindowExtension::startCommit(m_repo->root(), &window, {QStringLiteral("sub/")});
    QVERIFY(!commitWindow());
    QVERIFY(toggle->isChecked());
    QCOMPARE(files(panel.get())->files()->checkState(QStringLiteral("a.txt")), Qt::Unchecked);
    QCOMPARE(files(panel.get())->files()->checkState(QStringLiteral("sub/b.txt")), Qt::Checked);
    QCOMPARE(window.focusWidget(), panel->widget()->findChild<QPlainTextEdit *>(QStringLiteral("gitCommitMessage")));

    // Hidden: the window again.
    window.hide();
    GitWindowExtension::startCommit(m_repo->root(), &window);
    QVERIFY(commitWindow());
    commitWindow()->close();
    QTRY_VERIFY(!commitWindow());
    window.takeCentralWidget();
}

void GitPanelTest::testSections()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    FakeContext context;
    auto panel = std::make_unique<GitPanel>(&context, QList<QAction *>());
    const auto show = [this, &panel]() {
        panel->widget()->resize(330, 900);
        panel->widget()->show();
        panel->setRepository(m_repo->root(), m_repo->root());
        panel->activate();
        return QTest::qWaitFor([&panel]() {
            return changes(panel.get()).size() == 1;
        });
    };
    const auto button = [&panel](const char *name) {
        return panel->widget()->findChild<QToolButton *>(QLatin1String(name));
    };
    QVERIFY(show());
    QVERIFY(!button("gitDiffToggle")->isChecked());
    QVERIFY(button("gitCommitToggle")->isChecked());
    QVERIFY(!button("gitCommitsToggle")->isChecked());

    // Collapsed, the diff is not read.
    auto *diff = panel->widget()->findChild<QPlainTextEdit *>(QStringLiteral("gitPanelDiff"));
    files(panel.get())->setCurrentPath(QStringLiteral("a.txt"));
    QTest::qWait(200);
    QVERIFY(diff->toPlainText().isEmpty());
    auto *message = panel->widget()->findChild<QPlainTextEdit *>(QStringLiteral("gitCommitMessage"));
    QTRY_VERIFY(message->height() < 150); // the files get the room
    const int filesBefore = files(panel.get())->height();
    const int messageBefore = message->height();
    button("gitDiffToggle")->click();
    QTRY_VERIFY(diff->toPlainText().contains(QLatin1String("+changed")));
    QTRY_VERIFY2(files(panel.get())->height() < filesBefore - 150, qPrintable(QStringLiteral("%1 %2").arg(filesBefore).arg(files(panel.get())->height())));
    QVERIFY(qAbs(message->height() - messageBefore) <= 2);
    if (const QString file = qEnvironmentVariable("ORCINUS_GIT_PANEL_SCREENSHOT"); !file.isEmpty()) {
        QVERIFY(panel->widget()->grab().save(file + QStringLiteral("-narrow.png")));
    }

    // The height comes back, also in the next panel.
    auto *section = button("gitDiffToggle")->parentWidget()->parentWidget();
    auto *splitter = qobject_cast<QSplitter *>(section->parentWidget());
    QVERIFY(splitter);
    QList<int> sizes = splitter->sizes();
    const int wanted = sizes.at(1) + 60;
    sizes[0] -= 60;
    sizes[1] += 60;
    splitter->setSizes(sizes);
    QTRY_COMPARE(section->height(), wanted);
    Q_EMIT splitter->splitterMoved(0, 0); // as if the user had dragged it
    button("gitDiffToggle")->click();
    QTRY_VERIFY(section->height() < 50);
    button("gitDiffToggle")->click();
    QTRY_VERIFY(qAbs(section->height() - wanted) <= 2);
    panel.reset();
    panel = std::make_unique<GitPanel>(&context, QList<QAction *>());
    QVERIFY(show());
    QVERIFY(button("gitDiffToggle")->isChecked());
    button("gitDiffToggle")->click();

    // Too low: it scrolls, the parts keep their least height.
    button("gitDiffToggle")->click();
    button("gitCommitsToggle")->click();
    panel->widget()->resize(330, 300);
    QTRY_VERIFY(panel->widget()->findChild<QScrollArea *>()->verticalScrollBar()->maximum() > 0);
    QVERIFY(files(panel.get())->height() >= 90);
    button("gitDiffToggle")->click();
    button("gitCommitsToggle")->click();
}

void GitPanelTest::testWide()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    FakeContext context;
    GitPanel panel(&context, {});
    panel.widget()->resize(330, 700);
    panel.widget()->show();
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QTRY_COMPARE(changes(&panel).size(), 1);
    auto *toggle = panel.widget()->findChild<QToolButton *>(QStringLiteral("gitDiffToggle"));
    toggle->setChecked(true);
    const auto *diff = panel.widget()->findChild<QPlainTextEdit *>(QStringLiteral("gitPanelDiff"));
    const auto *message = panel.widget()->findChild<QPlainTextEdit *>(QStringLiteral("gitCommitMessage"));
    const auto rect = [&panel](const QWidget *widget) {
        return QRect(widget->mapTo(panel.widget(), QPoint(0, 0)), widget->size());
    };
    QTRY_VERIFY(rect(files(&panel)).bottom() < rect(diff).top());
    files(&panel)->setCurrentPath(QStringLiteral("a.txt"));
    for (int i = 0; i < 2; ++i) {
        panel.widget()->resize(1100, 330);
        QTRY_VERIFY(rect(files(&panel)).right() < rect(diff).left());
        QTRY_VERIFY(rect(diff).right() < rect(message).left());
        QVERIFY(diff->isVisible() && message->isVisible());
        QCOMPARE(files(&panel)->currentPath(), QStringLiteral("a.txt"));
        if (const QString file = qEnvironmentVariable("ORCINUS_GIT_PANEL_SCREENSHOT"); !file.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(panel.widget()->grab().save(file + QStringLiteral("-wide.png")));
        }
        panel.widget()->resize(330, 700);
        QTRY_VERIFY(rect(files(&panel)).bottom() < rect(diff).top());
        QTRY_VERIFY(rect(diff).bottom() < rect(message).top());
    }
    toggle->setChecked(false);
}

void GitPanelTest::testCollapsedSectionsGiveRoom()
{
    m_repo->write(QStringLiteral("a.txt"), "changed\n");
    FakeContext context;
    GitPanel panel(&context, {});
    panel.widget()->resize(480, 900);
    panel.widget()->show();
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QTRY_COMPARE(changes(&panel).size(), 1);
    const QStringList names{QStringLiteral("gitDiffToggle"), QStringLiteral("gitCommitToggle"), QStringLiteral("gitCommitsToggle")};
    QList<QToolButton *> buttons;
    for (const QString &name : names) {
        buttons.append(panel.widget()->findChild<QToolButton *>(name));
    }
    const auto section = [&buttons](int i) {
        return buttons.at(i)->parentWidget()->parentWidget();
    };
    auto *splitter = qobject_cast<QSplitter *>(section(0)->parentWidget());
    // Every combination, in an order in which only one of them changes each time.
    for (const int open : {7, 5, 4, 6, 2, 3, 1, 0, 1, 5, 7, 2}) {
        for (int i = 0; i < 3; ++i) {
            buttons.at(i)->setChecked(open & (1 << i));
        }
        QTest::qWait(30);
        int bottom = files(&panel)->parentWidget()->geometry().bottom();
        for (int i = 0; i < 3; ++i) {
            const QString state = QStringLiteral("open %1, section %2: %3 after %4").arg(open).arg(i).arg(section(i)->y()).arg(bottom);
            QVERIFY2(section(i)->y() - bottom <= splitter->handleWidth() + 1, qPrintable(state));
            bottom = section(i)->geometry().bottom();
        }
        QVERIFY(splitter->height() - bottom <= splitter->handleWidth() + 1);
    }
}

void GitPanelTest::testDragging()
{
    for (int i = 0; i < 60; ++i) {
        m_repo->write(QStringLiteral("many/%1.txt").arg(i), "x\n");
    }
    m_repo->write(QStringLiteral("a.txt"), QByteArray("changed line\n").repeated(500));
    FakeContext context;
    GitPanel panel(&context, {});
    panel.widget()->resize(480, 900);
    panel.widget()->show();
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    QTRY_COMPARE(changes(&panel).size(), 2);
    files(&panel)->setCurrentPath(QStringLiteral("a.txt"));
    auto *diffToggle = panel.widget()->findChild<QToolButton *>(QStringLiteral("gitDiffToggle"));
    auto *commitToggle = panel.widget()->findChild<QToolButton *>(QStringLiteral("gitCommitToggle"));
    diffToggle->setChecked(true);
    QWidget *diffSection = diffToggle->parentWidget()->parentWidget();
    auto *splitter = qobject_cast<QSplitter *>(diffSection->parentWidget());
    for (const bool commitOpen : {true, false}) {
        commitToggle->setChecked(commitOpen);
        QTest::qWait(300);
        QSplitterHandle *handle = splitter->handle(1); // above the diff
        const QPoint grip = handle->rect().center();
        QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, grip);
        const int start = handle->y();
        QElapsedTimer timer;
        timer.start();
        int worst = 0;
        qint64 slowest = 0;
        for (int step = 1; step <= 60; ++step) {
            const int target = start - step * 2;
            QElapsedTimer one;
            one.start();
            QTest::mouseMove(handle, QPoint(grip.x(), grip.y() + target - handle->y()));
            QCoreApplication::processEvents();
            slowest = qMax(slowest, one.elapsed());
            worst = qMax(worst, qAbs(handle->y() - target));
        }
        const qint64 elapsed = timer.elapsed();
        QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, grip);
        const QString result =
            QStringLiteral("commit open %1: off by up to %2 px, %3 ms for 60 steps, slowest %4 ms").arg(commitOpen).arg(worst).arg(elapsed).arg(slowest);
        qInfo().noquote() << result;
        QVERIFY2(worst <= 2, qPrintable(result));
        // And it stays there.
        const int end = handle->y();
        QTest::qWait(300);
        QCOMPARE(handle->y(), end);
        QCOMPARE(diffSection->height(), splitter->sizes().at(1));
    }
    diffToggle->setChecked(false);
    commitToggle->setChecked(true);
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

void GitPanelTest::testSwitchSaysSoInThePanel()
{
    // The result of push, pull, switch… appears where it was started, not only in the status bar.
    m_repo->git("branch topic");
    FakeContext context;
    GitPanel panel(&context, {});
    panel.widget()->resize(330, 800);
    panel.widget()->show();
    panel.setRepository(m_repo->root(), m_repo->root());
    panel.activate();
    auto *done = panel.widget()->findChild<KMessageWidget *>(QStringLiteral("gitDone"));
    QVERIFY(done->isHidden());
    auto *menu = qobject_cast<BranchMenu *>(panel.widget()->findChild<QToolButton *>(QStringLiteral("gitBranch"))->menu());
    menu->populate();
    find(*menu, QStringLiteral("topic"))->trigger();
    QTRY_VERIFY(done->isVisible());
    QVERIFY(done->text().contains(QLatin1String("topic")));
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
            shown = widget->findChild<QPlainTextEdit *>(QStringLiteral("gitErrorOutput"))->toPlainText().contains(QLatin1String("a.txt"))
                && widget->findChild<QLabel *>(QStringLiteral("gitErrorExplanation"))->text().contains(QLatin1String("a.txt"));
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
