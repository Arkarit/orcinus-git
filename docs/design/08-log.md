<!--
SPDX-FileCopyrightText: 2026 Orcinus contributors
SPDX-License-Identifier: CC0-1.0
-->

# 8. The log

## TortoiseGit

Three parts: the list of commits (graph, hash, actions, message, author, date) with labels for branches and tags,
the whole message, and the files of the commit in the common file list. A filter field searches messages, authors and
paths.

![TortoiseGit: the log](reference/tortoisegit-logmessages.png)

## Orcinus

- The same three parts in a window, also for one file or folder (*Show Log*).
- First without the graph: labels, message, author, date; the next commits load while scrolling.
- Filter for message, author, path and hash.
- Labels colored as in TortoiseGit: current branch red, local branches green, remote branches peach, tags yellow.
- The menu of a commit: Copy Hash, Create Branch Here…, Switch to This…, Revert This Commit…; of a file: Compare with
  Previous, Save As….
- The graph is a step of its own afterwards.
