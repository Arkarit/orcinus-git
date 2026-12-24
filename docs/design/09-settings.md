<!--
SPDX-FileCopyrightText: 2026 Orcinus contributors
SPDX-License-Identifier: CC0-1.0
-->

# 9. Settings

**Reminder (user, 2026-12-18): all of this has to be configurable.** This page collects what the sections
need, so nothing is forgotten.

**Where (decided 2026-12-19):** settings of the plugin are in *Configure Orcinus → Plugins → Git*, those that only concern the panel in *Configure Orcinus → Panels → Git*. "Settings page" below
means it is there; "fixed" that it is still missing.

Where git has a setting of its own, we use that one instead of a second one, and the page edits it.

## Programs

| Setting | Default | Now |
|---|---|---|
| Diff program | git's `diff.guitool`, then `diff.tool`, then Kompare, Meld, KDiff3, then our own window | settings page; a program is saved in the user's git settings (`diff.guitool`) |
| Merge program | git's `merge.guitool`, then `merge.tool`, then KDiff3, Meld | section 7 |

## Lists and panel

| Setting | Default | Now |
|---|---|---|
| Columns and sorting, per list | as TortoiseGit | works, right click on the header |
| Action of a double click | compare with base | settings page |
| Untracked files mark the folders above them as modified (TortoiseSVN has the same option) | off | settings page (General); on also marks wholly untracked folders |
| Colors of the states | from the color scheme | fixed |
| Last commits in the panel | shown, 20 | settings page of the panel; the button in the panel hides them as well |
| Link files with the view | expand folders | settings page of the panel; the button in the panel switches it off and on (Orcinus #41) |
| Fetch from time to time | off | section 6 |

## Commit

| Setting | Default | Now |
|---|---|---|
| Show untracked files | on | settings page; a check box with their number in the commit window and in *Working Tree*. Opened for some files, the commit window always lists all changes (the option "only these files" was dropped 2026-12-24: it hid changes, and its "Show all" link broke the check box) |
| Length of the summary line for the hint | 72 | settings page |
| Number of recent messages that are kept | 25 | section 3 |
| Action of the main button | Commit | section 3 |

## Git LFS

| Setting | Default | Now |
|---|---|---|
| Warn about large files without an LFS rule, from | 50 MiB | settings page; 0 turns it off |

## Per repository (issue #18)

User name and e-mail, remotes, pull with merge or rebase. These are settings of git (`git config --local`).
