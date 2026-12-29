<!--
SPDX-FileCopyrightText: 2026 Orcinus contributors
SPDX-License-Identifier: CC0-1.0
-->

# 7. Branches, merge, conflicts

## TortoiseGit

- **Create Branch**: name, base (HEAD, branch, tag, commit), *Switch to new branch*.
- **Switch/Checkout**: choose a branch, tag or commit, optionally creating a branch.
- **Merge**: from a branch, tag or commit; options *Squash*, *No fast forward*, *No commit*; message.
- **Conflicts**: *Edit conflicts* starts the merge tool; *Resolved*, *Resolve using mine / theirs*. The dialog *Resolve*
  lists all of them. *Abort Merge* goes back.
- **Stash**: save with a message, pop, apply, list.

![TortoiseGit: merge](reference/tortoisegit-merge.png)

![TortoiseGit: the list of conflicts with its menu](reference/tortoisegit-resolveconflict.png)

## Orcinus

Done: the *Branches* menu to switch, create and delete; the menu *Stash*, *Merge…*, *Abort Merge* and the
conflict entries of the context menu, *New Branch…* with a start and
*New Tag…* (2026-12-27).

- A new branch with the name of a tag, or the other way round, gets a warning: git allows it, but it is ambiguous.
- **New Branch…** gets the base (current commit, branch, tag) and *Switch to the new branch*, on by default.
- **Merge…**: choose the branch, see how many commits it brings, *No fast forward* and *Squash*. If files are changed
  but not committed, it recommends to commit first, as the manual of TortoiseGit does.
- **Conflicts** are the first group in the file list. *Edit Conflicts…* starts the merge tool of git (`merge.tool`),
  otherwise KDiff3 or Meld, through `git mergetool` (no backup files); git marks the file as resolved when the program
  saved it. *Use Mine (main)* and *Use Theirs (feature/x)* are there for binary files above all; the
  branches are named if a merge is in progress and they differ, for a popped stash it is only *Use Mine* and *Use
  Theirs*. *Mark as Resolved* refuses files with conflict markers.
  Not offered during a rebase, where git swaps "ours" and "theirs".
- The **suggested commit message** lists the resolved conflicts: "- a.txt: Resolved using mine", "using theirs",
  "manually" or "by deleting the file", always in English like git's own first line. What counts is the result, compared
  with the two versions git remembers until the commit (`git ls-files --resolve-undo`), so it also works for KDiff3 or
  the terminal. The list follows each resolved conflict until the user changes the message.
- **Abort Merge** in the panel while a merge is in progress (and in the menu *Branches* instead of *Merge…*); asks first.
  The same for a cherry-pick or a revert that stopped; a rebase stays for the terminal.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/merge-dark.svg">
  <img alt="Mockup of the Merge dialog, Abort Merge in the panel, and the menu of a file with conflicts" src="mockups/merge-light.svg">
</picture>
- **Stash**: the menu *Stash* in the menu *Git*, next to *Branches*, and in the context menu of the root. *Stash Changes…*
  opens a window like the one of *Revert…*: all changes with check boxes, the diff of the current one, and a name
  (optional). All versioned files are checked, untracked ones are not. It is also in the context menu of changed files and
  folders (view and panel); then only these are checked. Always whole files. The others stay exactly as they are and are not
  in the stash: `git stash push -- <files>` would also take what is staged in other files, and only half of a renamed
  file, so git gets a temporary index (`GitRepository::stash()`).
  *Pop "name"* below it takes the newest stash, as from a stack. *Stash List…* opens a window with all of them (like the log:
  the files of the current one, also the untracked ones, and the diff). Its menu: *View* (all changes as text, also a double
  click), *Apply*, *Apply and Delete*, *Delete…* after a question. Not "pop" there: any entry can be chosen, so it is no
  stack. If the changes conflict, the stash is always kept.
  If switching the branch fails because of local changes (or untracked files in the way), the error offers *Stash and
  Switch*: it stashes them under the name "Before switching from <branch> to <branch>" and switches. They are not
  popped by themselves, since they may conflict with the other branch.
  Until 2026-12-29 all this was called *Put Aside*; "stash" is the word of git and of the other programs.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/stash-dark.svg">
  <img alt="Mockup of the menu Stash, its window, and Stash and Switch" src="mockups/stash-light.svg">
</picture>

Decided (2026-12-27): tags can be created at any time: *Branches → New Tag…* (name, optional message for an annotated
tag, *Push the tag to origin*, remembered), later also in the log. *New Branch…* starts at the current commit, a branch,
a remote branch or a tag, and *Switch to the new branch* can be turned off.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/tags-dark.svg">
  <img alt="Mockup of New Branch with a start and New Tag" src="mockups/tags-light.svg">
</picture>
