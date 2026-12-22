/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_TESTREPOSITORY_H
#define ORCINUSGIT_TESTREPOSITORY_H

#include <Orcinus/WindowContext>

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

/// No user settings (signing, hooks, templates) in the test repositories, and a folder of its own
/// for what the plugin remembers and its settings: the tests may run at the same time.
inline void isolateGit()
{
    static const QTemporaryDir state;
    qputenv("XDG_STATE_HOME", state.path().toUtf8());
    static const QTemporaryDir settings;
    qputenv("XDG_CONFIG_HOME", settings.path().toUtf8());
    qputenv("GIT_CONFIG_GLOBAL", "/dev/null");
    qputenv("GIT_CONFIG_NOSYSTEM", "1");
    qputenv("GIT_AUTHOR_NAME", "Test");
    qputenv("GIT_AUTHOR_EMAIL", "test@example.org");
    qputenv("GIT_COMMITTER_NAME", "Test");
    qputenv("GIT_COMMITTER_EMAIL", "test@example.org");
}

/// A throwaway repository with the branch "main".
class TestRepository
{
public:
    TestRepository()
    {
        git("init -q -b main");
    }

    QString root() const
    {
        return QFileInfo(m_dir.path()).canonicalFilePath();
    }

    QString path(const QString &name) const
    {
        return root() + QLatin1Char('/') + name;
    }

    /// @p arguments are separated by spaces. @return The output; warns if git fails.
    QString git(const char *arguments, bool mayFail = false) const
    {
        QProcess process;
        process.setWorkingDirectory(root());
        process.start(QStringLiteral("git"), QString::fromUtf8(arguments).split(QLatin1Char(' ')));
        process.waitForFinished();
        if (process.exitCode() != 0 && !mayFail) {
            qWarning() << arguments << process.readAllStandardError();
        }
        return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
    }

    void write(const QString &name, const QByteArray &content) const
    {
        QDir().mkpath(QFileInfo(path(name)).path());
        QFile file(path(name));
        if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size()) {
            qWarning() << "cannot write" << name;
        }
    }

    QByteArray read(const QString &name) const
    {
        QFile file(path(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    void commitAll(const char *message) const
    {
        git("add -A");
        git(QByteArray(QByteArrayLiteral("commit -q -m ") + message).constData());
    }

    /// The short status, one line per file.
    QString status() const
    {
        QProcess process; // not git(): the first line may start with a space
        process.setWorkingDirectory(root());
        process.start(QStringLiteral("git"), {QStringLiteral("status"), QStringLiteral("--porcelain")});
        process.waitForFinished();
        return QString::fromUtf8(process.readAllStandardOutput());
    }

private:
    QTemporaryDir m_dir;
};

/// A main window that shows one folder and remembers what it was asked for.
class FakeContext : public Orcinus::WindowContext
{
public:
    QUrl url() const override
    {
        return m_url;
    }
    void setUrl(const QUrl &url)
    {
        m_url = url;
        Q_EMIT urlChanged(url);
    }
    QList<QUrl> selectedItems() const override
    {
        return selected;
    }
    void openUrl(const QUrl &url, OpenTarget = OpenTarget::ActiveView) override
    {
        setUrl(url);
    }
    void selectItems(const QList<QUrl> &urls) override
    {
        selected = urls;
    }
    void revealItems(const QList<QUrl> &urls, Reveal mode) override
    {
        revealed = urls;
        lastReveal = mode;
    }
    void refreshItemStates() override
    {
    }
    QWidget *window() const override
    {
        return mainWindow;
    }
    bool isAiAvailable() const override
    {
        return true;
    }
    void askAi(const QString &prompt) override
    {
        aiPrompts.append(prompt);
    }

    QList<QUrl> selected;
    QList<QUrl> revealed;
    Reveal lastReveal = Reveal::Expand;
    QWidget *mainWindow = nullptr;
    QStringList aiPrompts;

private:
    QUrl m_url;
};

#endif
