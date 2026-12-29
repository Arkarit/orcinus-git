/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gitplugin.h"
#include "gitwindowplugin.h"

#include <orcinus/version.h>

#include <KFileItem>
#include <KPluginFactory>
#include <KPluginMetaData>

#include <QAction>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

// The plugin against a real working tree made with the git command.
class GitPluginTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void testThePluginLoads();
    void testStatesOfItems();
    void testStatesThroughSymlink();
    void testActionsForNewFiles();
    void testRevertForTheRoot();

private:
    void git(const QStringList &arguments);
    void write(const QString &path, const QByteArray &content = QByteArrayLiteral("text\n"));
    KFileItem item(const QString &path) const;

    std::unique_ptr<QTemporaryDir> m_dir;
};

void GitPluginTest::initTestCase()
{
    if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty()) {
        QSKIP("git is not installed");
    }
    // No user settings (signing, hooks, templates) in the test repositories.
    qputenv("GIT_CONFIG_GLOBAL", "/dev/null");
    qputenv("GIT_CONFIG_NOSYSTEM", "1");
    qputenv("GIT_AUTHOR_NAME", "Test");
    qputenv("GIT_AUTHOR_EMAIL", "test@example.org");
    qputenv("GIT_COMMITTER_NAME", "Test");
    qputenv("GIT_COMMITTER_EMAIL", "test@example.org");
}

void GitPluginTest::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    git({QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    write(QStringLiteral(".gitignore"), QByteArrayLiteral("build/\n"));
    write(QStringLiteral("unchanged.txt"));
    write(QStringLiteral("modified.txt"));
    write(QStringLiteral("staged.txt"));
    write(QStringLiteral("sub/inner.txt"));
    git({QStringLiteral("add"), QStringLiteral(".")});
    git({QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("start")});

    write(QStringLiteral("modified.txt"), QByteArrayLiteral("changed\n"));
    write(QStringLiteral("staged.txt"), QByteArrayLiteral("changed\n"));
    git({QStringLiteral("add"), QStringLiteral("staged.txt")});
    write(QStringLiteral("sub/inner.txt"), QByteArrayLiteral("changed\n"));
    write(QStringLiteral("new file.txt"));
    write(QStringLiteral("build/out.o"));
}

void GitPluginTest::cleanup()
{
    m_dir.reset();
}

void GitPluginTest::git(const QStringList &arguments)
{
    QProcess process;
    process.setWorkingDirectory(m_dir->path());
    process.start(QStringLiteral("git"), arguments);
    QVERIFY(process.waitForFinished());
    QVERIFY2(process.exitCode() == 0, process.readAllStandardError().constData());
}

void GitPluginTest::write(const QString &path, const QByteArray &content)
{
    const QString filePath = m_dir->filePath(path);
    QDir().mkpath(QFileInfo(filePath).absolutePath());
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

KFileItem GitPluginTest::item(const QString &path) const
{
    KFileItem fileItem(QUrl::fromLocalFile(m_dir->filePath(path)));
    fileItem.setDelayedMimeTypes(true);
    return fileItem;
}

void GitPluginTest::testThePluginLoads()
{
    const KPluginMetaData metaData(QStringLiteral(ORCINUS_GIT_PLUGIN_FILE));
    QVERIFY(metaData.isValid());
    QCOMPARE(metaData.pluginId(), QStringLiteral("orcinus_git"));
    QCOMPARE(metaData.name(), QStringLiteral("Git (Orcinus)"));
    QCOMPARE(metaData.rawData().value(QLatin1String(ORCINUS_PLUGIN_API_VERSION_KEY)).toString(),
             QStringLiteral("%1.%2").arg(ORCINUS_PLUGIN_API_VERSION_MAJOR).arg(ORCINUS_PLUGIN_API_VERSION_MINOR));
    QVERIFY(metaData.isEnabledByDefault());

    // One module, two plugins, as Orcinus asks for them.
    const auto factory = KPluginFactory::loadFactory(metaData);
    QVERIFY2(factory, qPrintable(factory.errorText));
    const std::unique_ptr<KVersionControlPlugin> vcs(factory.plugin->create<KVersionControlPlugin>());
    QVERIFY(vcs);
    QCOMPARE(vcs->fileName(), QStringLiteral(".git"));
    const std::unique_ptr<Orcinus::WindowPlugin> window(factory.plugin->create<Orcinus::WindowPlugin>());
    QVERIFY(window);
}

void GitPluginTest::testStatesOfItems()
{
    GitPlugin plugin;
    QCOMPARE(plugin.localRepositoryRoot(m_dir->filePath(QStringLiteral("sub"))), m_dir->path());
    QVERIFY(plugin.beginRetrieval(m_dir->path()));
    QCOMPARE(plugin.itemVersion(item(QStringLiteral("unchanged.txt"))), KVersionControlPlugin::NormalVersion);
    QCOMPARE(plugin.itemVersion(item(QStringLiteral("modified.txt"))), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QCOMPARE(plugin.itemVersion(item(QStringLiteral("staged.txt"))), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QCOMPARE(plugin.itemVersion(item(QStringLiteral("new file.txt"))), KVersionControlPlugin::UnversionedVersion);
    QCOMPARE(plugin.itemVersion(item(QStringLiteral("sub"))), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QCOMPARE(plugin.itemVersion(item(QStringLiteral("build"))), KVersionControlPlugin::IgnoredVersion);
    plugin.endRetrieval();

    // From a subfolder, the paths are still relative to the root.
    QVERIFY(plugin.beginRetrieval(m_dir->filePath(QStringLiteral("sub"))));
    QCOMPARE(plugin.itemVersion(item(QStringLiteral("sub/inner.txt"))), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    plugin.endRetrieval();

    // Outside of a working tree.
    QTemporaryDir outside;
    QVERIFY(!plugin.beginRetrieval(outside.path()));
}

void GitPluginTest::testStatesThroughSymlink()
{
    // The view shows the path with the link, git reports the resolved one.
    QTemporaryDir elsewhere;
    const QString link = elsewhere.filePath(QStringLiteral("link"));
    QVERIFY(QFile::link(m_dir->path(), link));
    const auto linked = [&link](const QString &path) {
        KFileItem fileItem(QUrl::fromLocalFile(link + QLatin1Char('/') + path));
        fileItem.setDelayedMimeTypes(true);
        return fileItem;
    };

    GitPlugin plugin;
    QCOMPARE(plugin.localRepositoryRoot(link + QStringLiteral("/sub")), link);
    QVERIFY(plugin.beginRetrieval(link));
    QCOMPARE(plugin.itemVersion(linked(QStringLiteral("modified.txt"))), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    QCOMPARE(plugin.itemVersion(linked(QStringLiteral("unchanged.txt"))), KVersionControlPlugin::NormalVersion);
    plugin.endRetrieval();
    QVERIFY(plugin.beginRetrieval(link + QStringLiteral("/sub")));
    QCOMPARE(plugin.itemVersion(linked(QStringLiteral("sub/inner.txt"))), KVersionControlPlugin::LocallyModifiedUnstagedVersion);
    plugin.endRetrieval();
}

void GitPluginTest::testActionsForNewFiles()
{
    const auto names = [](const QList<QAction *> &actions) {
        // "Git Commit…", then the submenu "Git" with "Check for Modifications…" and "Show Log…" first.
        QStringList list;
        const QList<QAction *> inMenu = actions.at(1)->menu()->actions();
        for (const QAction *action : inMenu) {
            if (!action->isSeparator()) {
                list.append(action->objectName());
            }
        }
        return list.mid(2);
    };
    write(QStringLiteral("new folder/x.txt"));
    QTemporaryDir elsewhere;
    const QString link = elsewhere.filePath(QStringLiteral("link"));
    QVERIFY(QFile::link(m_dir->path(), link));
    const KFileItem linked(QUrl::fromLocalFile(link + QStringLiteral("/new file.txt")));

    GitPlugin plugin;
    QVERIFY(plugin.beginRetrieval(m_dir->path()));
    QCOMPARE(names(plugin.versionControlActions({item(QStringLiteral("modified.txt")), item(QStringLiteral("build"))})), QStringList());
    QCOMPARE(names(plugin.versionControlActions({item(QStringLiteral("new folder"))})), QStringList({QStringLiteral("gitAdd"), QStringLiteral("gitIgnore")}));
    plugin.endRetrieval();
    // The view reads each expanded folder after its parent: the menu of a file above still knows that it is new.
    QVERIFY(plugin.beginRetrieval(m_dir->filePath(QStringLiteral("sub"))));
    plugin.endRetrieval();
    QCOMPARE(names(plugin.versionControlActions({item(QStringLiteral("new folder"))})), QStringList({QStringLiteral("gitAdd"), QStringLiteral("gitIgnore")}));

    // Also through a symbolic link, and only for the new one of the files.
    QVERIFY(plugin.beginRetrieval(link));
    const QList<QAction *> actions = plugin.versionControlActions({linked, KFileItem(QUrl::fromLocalFile(link + QStringLiteral("/modified.txt")))});
    QCOMPARE(names(actions), QStringList({QStringLiteral("gitAdd"), QStringLiteral("gitIgnore"), QStringLiteral("gitIgnoreType")}));
    QSignalSpy changed(&plugin, &KVersionControlPlugin::itemVersionsChanged);
    const QList<QAction *> inMenu = actions.at(1)->menu()->actions();
    const auto add = std::find_if(inMenu.cbegin(), inMenu.cend(), [](const QAction *action) {
        return action->objectName() == QLatin1String("gitAdd");
    });
    QVERIFY(add != inMenu.cend());
    (*add)->trigger();
    QVERIFY(changed.wait());
    QVERIFY(plugin.beginRetrieval(link));
    QCOMPARE(plugin.itemVersion(linked), KVersionControlPlugin::AddedVersion);
}

void GitPluginTest::testRevertForTheRoot()
{
    GitPlugin plugin;
    const auto names = [this, &plugin]() {
        QStringList list;
        const QList<QAction *> actions = plugin.versionControlActions({KFileItem(QUrl::fromLocalFile(m_dir->path()))});
        const QList<QAction *> inMenu = actions.at(1)->menu()->actions();
        for (const QAction *action : inMenu) {
            if (!action->isSeparator()) {
                list.append(action->objectName());
            }
        }
        return list.mid(2);
    };
    QVERIFY(plugin.beginRetrieval(m_dir->path()));
    // Also when an expanded folder without changes was read last. Never "Stop Versioning".
    QVERIFY(plugin.beginRetrieval(m_dir->filePath(QStringLiteral("build"))));
    QCOMPARE(names(), QStringList({QStringLiteral("gitRevert"), QStringLiteral("gitStash")}));

    // Files that git does not know cannot be reverted.
    git({QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("--hard")});
    QVERIFY(plugin.beginRetrieval(m_dir->path()));
    QCOMPARE(names(), QStringList{QStringLiteral("gitStash")});
}

QTEST_MAIN(GitPluginTest)

#include "gitplugintest.moc"
