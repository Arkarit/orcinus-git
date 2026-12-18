<!--
SPDX-FileCopyrightText: 2026 Orcinus contributors
SPDX-License-Identifier: CC0-1.0
-->

# 9. Settings

**Reminder (user, 2026-12-18): all of this has to be configurable.** This page collects what the sections
need, so nothing is forgotten when the settings page is built. Until then the defaults below are fixed.

Where git has a setting of its own, we use that one instead of a second one, and the page edits it.

## Programs

| Setting | Default | Now |
|---|---|---|
| Diff program | git's `diff.guitool`, then `diff.tool`, then Kompare, Meld, KDiff3, then our own window | works, set in git only |
| Merge program | git's `merge.guitool`, then `merge.tool`, then KDiff3, Meld | section 7 |

## Lists and panel

| Setting | Default | Now |
|---|---|---|
| Columns and sorting, per list | as TortoiseGit | works, right click on the header |
| Action of a double click | compare with base | fixed |
| Colors of the states | from the color scheme | fixed |
| Last commits in the panel | shown, 20 | can be collapsed; the number is fixed |
| Fetch from time to time | off | section 6 |

## Commit

| Setting | Default | Now |
|---|---|---|
| Opened for some files: show all changes, or only these | all | fixed |
| Show not versioned files | on | fixed; in the window *Working Tree* a check box |
| Length of the summary line for the hint | 72 | fixed |
| Number of recent messages that are kept | 25 | section 3 |
| Action of the main button | Commit | section 3 |

## Git LFS

| Setting | Default | Now |
|---|---|---|
| Warn about large files without an LFS rule, from | 50 MB | section 4 |

## Per repository (issue #18)

User name and e-mail, remotes, pull with merge or rebase. These are settings of git (`git config --local`).

## Needs the plugin API

Settings pages for plugins (decision D5, phase P4 of the API plan in Orcinus).
