<!--
SPDX-FileCopyrightText: 2026 Orcinus contributors
SPDX-License-Identifier: CC0-1.0
-->

# 3. Committing

## TortoiseGit

![TortoiseGit: the commit dialog](reference/tortoisegit-commit.png)

From top to bottom:

- *Commit to:* the branch, with *new branch* to create one for this commit
- The message, with the position in the line; recent messages and the file names can be inserted
- *Amend Last Commit*, *Set author date*, *Set author*, *Add Signed-off-by*
- *Check:* All, None, Unversioned, Versioned, Added, Deleted, Modified, Files, Submodules
- The file list with check boxes. Changes are checked, files that are not versioned are not; checking one
  adds it.
- *Show Unversioned Files*, *Show Whole Project*, *Message only*, and "n files selected, m files total"
- *View Patch* opens the diff in a window at the side
- The main button has a menu: *Commit*, *ReCommit* (the dialog stays open), *Commit & Push*. Ctrl+Enter
  commits.
- Afterwards a progress window offers the next step, e.g. *Push*.

**Parts of a file** are awkward: *Restore after commit* keeps a copy of the file, the user removes what
should not be committed, and the copy comes back after the commit. Since version 2.13 there is also an
experimental "Staging support" with a separate patch window. Users ask for the way of TortoiseHg
([#2620](https://gitlab.com/tortoisegit/tortoisegit/-/issues/2620)).

## TortoiseHg

![TortoiseHg: the commit tool](reference/tortoisehg-commit.png)

The diff is part of the window, and each change in it can be taken out of the commit. The file then has
a special, partial check state. Files on disk are never touched; excluded changes can be struck out.

## Orcinus

**One content, three places** (decided 2026-12-18). Who likes TortoiseGit works with overlays, the context menu and a
window; who likes a workbench has Git next to the files all the time. Both use the same widgets and the same state:

| Place | Layout |
|---|---|
| Window *Commit* | message, list and diff; not modal, one per repository |
| Panel, docked at a side | list, below it *Diff*, *Commit* and *Last Commits*, each can be collapsed |
| Panel, docked at the bottom or detached | message, list and diff side by side, as soon as there is room (about 800 px) |

- **The state belongs to the repository**, not to the place: the message, the check boxes, the chosen changes. What is
  started in the panel can be finished in the window. Both can be open, they follow each other. The message
  is also kept when Orcinus is closed.
- ***Git Commit…*** uses the panel if it is visible: it checks the files and puts the cursor into the message.
  Otherwise it opens the window. If *Commit* is collapsed in the panel, it is opened.
- **New changes** that appear while the user works are checked, as at the start; not versioned files are not. A box the
  user has changed stays as it is. While a message is being written, a note says how many came, with a link to uncheck
  them (decided 2026-12-19).
- **After a commit** the message is cleared, and a line says what was committed, with the link *Push*. The panel
  stays, the window closes (except with *Commit and Stay*).
- *Commit* is only enabled with a message and a file. While a merge is in progress, the panel says so above the list.

### The window

TortoiseGit's layout, with TortoiseHg's diff next to the list.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/commit-dark.svg">
  <img alt="Mockup of the commit dialog: message, file list, diff with a check box per change" src="mockups/commit-light.svg">
</picture>

- **The message comes first**, as in TortoiseGit. Recent messages are kept per repository.
- **Opened on files or folders**, only they are checked, but the list shows the whole repository. (TortoiseGit
  hides the rest; a forgotten file is easier to see this way.)
- **Commit and Stay** is our name for *ReCommit*, which says little. *Commit and Push* asks to publish the
  branch if needed.
- **No progress window.** If hooks take long, the dialog shows it; errors stay in the dialog.

### The panel

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/panel-dark.svg">
  <img alt="Mockup of the Git panel at the side: the same panel three times, with different parts open" src="mockups/panel-light.svg">
</picture>

- The message is below the list here: the way goes from top to bottom, and *Commit* is at the same place as in the window.
- The button with the arrow has the recent messages.
- **Diff, Commit and Last Commits can be collapsed** (idea of the user, 2026-12-19), each on its own. At the start
  only *Commit* is open. The panel remembers which parts are open and how high they are; the borders between them can
  be dragged. The file list is always there and gets the room that is left.
- **A collapsed part still says the essential**: the file of the diff, how many files are chosen.
- The diff follows the current file and has the check boxes for single changes, as in the window. While it is
  collapsed, it is not read. A double click still opens the diff program.
- If the panel is too low for all open parts, it scrolls as a whole instead of squeezing them.

Docked at the bottom, or detached, the parts are side by side; they can be collapsed there as well:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/panel-wide-dark.svg">
  <img alt="Mockup of the wide Git panel: message, files and the diff with check boxes side by side" src="mockups/panel-wide-light.svg">
</picture>

### Choosing single changes

- Each change (hunk) in the diff has a check box, also toggled with Space. The check box of the file is
  partial when only some are chosen.
- Changes that are not chosen are dimmed and struck out. They stay in the file for a later commit.
- As a whole only: added, deleted and renamed files, binary files, LFS files, and the conclusion of a merge.
- If a part of a file was staged in a terminal, the dialog starts with these changes chosen, where they
  match whole hunks. Otherwise the file starts completely checked, with a note.
- Single lines: later, with the same display.

**How it works inside.** The commit is made from an index of its own (`GIT_INDEX_FILE`): it starts as
`HEAD`, gets the checked files and, for partial files, a patch of the chosen hunks (`git apply --cached`).
So nothing else that is staged can slip in or stand in the way, and a failing hook leaves everything as it
was. The files on disk are never written. After a successful commit the real index takes over the
committed state of exactly these files.

**Tests before it is used:** files without a newline at the end, CRLF, `autocrlf`, other encodings, a file
changed while the dialog is open, hooks that change files, many hunks.

## Left out

Author and author date, bug tracker fields, spell checker snippets, *Message only*.
*Add Signed-off-by* can follow; some projects require it.

## State

Done (2026-12-19): the state per repository (`CommitDraft`), the window, the panel with its three parts, side by side from
800 px. To come: the LFS safeguards (section 4), the check boxes for single changes, *new branch* in the window
(section 7).

Files in a new folder are listed one by one; *Git Ignore Folder …* in their menu ignores all of it. With more than 2000 changed
files, new folders are one entry again.

## Open


- Should *Commit and Push* become the default after it was used once? Proposal: no. The button always
  commits, because a push cannot be taken back easily.
