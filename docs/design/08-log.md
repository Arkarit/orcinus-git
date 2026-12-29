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

Done (2026-12-27): the window *Log* (*Git → Show Log…*, *Git › Show Log…* in the context menu for one file or folder or
the whole repository) with the commits (labels, message, author, date, hash), the whole message, the changed files of
the current commit and, next to them (2026-12-29), the changes of the current file; 500 commits at a time while scrolling, *All branches*. The filter searches message subjects, authors
and hashes; it reads all commits first (the history of Orcinus takes 0.1 s). Not yet: filtering by path in the field,
the graph.

- The same three parts in a window, also for one file or folder (*Show Log*).
- First without the graph: labels, message, author, date; the next commits load while scrolling.
- Filter for message, author, path and hash.
- Labels colored as in TortoiseGit: current branch red, local branches green, remote branches peach, tags yellow.
- The menu of a commit: Copy Hash, Create Branch Here…, Create Tag Here…, Switch to This Commit… (detached, asks first),
  Revert This Commit… (a new commit; not for merges); of a file: Compare with Previous Version (the diff program, else as
  text; also a double click), Save This Version As… (with the content of Git LFS), Show Log of This File.
- The graph is a step of its own afterwards.
