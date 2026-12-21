/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITAITOOLS_H
#define ORCINUSGIT_GITAITOOLS_H

#include <Orcinus/AiTool>

#include <QList>

namespace Orcinus
{
class WindowContext;
}

/**
 * The tools of the Git plugin for the AI agent (Orcinus plugin API 0.4): reading the state of a
 * repository, local changes (add, commit, branches, Git LFS rules) and what reaches the remote
 * (fetch, pull, push, locks). Orcinus asks the user before each call as they set it up.
 *
 * Every tool works on the repository that contains "path", or the one the window shows. Git
 * runs in a worker thread; fetch, pull, push and branch switches are the same jobs as the menu's,
 * with their progress and questions.
 */
namespace GitAiTools
{
/// @return All tools, whether the window shows a repository or not.
QList<Orcinus::AiToolInfo> tools();

/// Runs @p call; answers it now or later.
void call(Orcinus::AiToolCall *call, Orcinus::WindowContext *context);

/// At most this many characters of a diff go to the agent.
constexpr int MaxDiff = 100000;
/// At most this many changed files are listed.
constexpr int MaxEntries = 500;
}

#endif
