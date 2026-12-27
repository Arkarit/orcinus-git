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

Done: the *Branches* menu to switch, create and delete; the menu *Put Aside*, *Merge…*, *Abort Merge* and the
conflict entries of the context menu, *New Branch…* with a start and
*New Tag…* (2026-12-27).

- **New Branch…** gets the base (current commit, branch, tag) and *Switch to the new branch*, on by default.
- **Merge…**: choose the branch, see how many commits it brings, *No fast forward* and *Squash*. If files are changed
  but not committed, it recommends to commit first, as the manual of TortoiseGit does.
- **Conflicts** are the first group in the file list. *Edit Conflicts…* starts the merge tool of git (`merge.tool`),
  otherwise KDiff3 or Meld, through `git mergetool` (no backup files); git marks the file as resolved when the program
  saved it. *Use the Version of …* (both sides) is there for binary files above all; the menu names the branches, since
  "mine" and "theirs" are easily mixed up. Without a merge in progress (changes brought back, a squash) they are
  *Use the Current Version* and *Use the Incoming Version*. *Mark as Resolved* refuses files with conflict markers.
  Not offered during a rebase, where git swaps "ours" and "theirs".
- **Abort Merge** in the panel while a merge is in progress (and in the menu *Branches* instead of *Merge…*); asks first.
  The same for a cherry-pick or a revert that stopped; a rebase stays for the terminal.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/merge-dark.svg">
  <img alt="Mockup of the Merge dialog, Abort Merge in the panel, and the menu of a file with conflicts" src="mockups/merge-light.svg">
</picture>
- **Stash**: the menu *Put Aside* in the menu *Git*, next to *Branches*. *Put Changes Aside…* asks for a name (optional) and
  whether untracked files go along (remembered, off at first). Below it the changes put aside, the newest first, with branch
  and date: a click brings them back; if they conflict, they stay in the list. *Delete ›* removes them after a question.
  If switching the branch fails because of local changes (or untracked files in the way), the error offers *Put Aside and
  Switch*: it puts them aside under the name "Changes on <branch> before switching the branch" and switches. They are not
  brought back by themselves, since they may conflict with the other branch.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/stash-dark.svg">
  <img alt="Mockup of the menu Put Aside, its dialog, and Put Aside and Switch" src="mockups/stash-light.svg">
</picture>

Decided (2026-12-27): tags can be created at any time: *Branches → New Tag…* (name, optional message for an annotated
tag, *Push the tag to origin*, remembered), later also in the log. *New Branch…* starts at the current commit, a branch,
a remote branch or a tag, and *Switch to the new branch* can be turned off.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/tags-dark.svg">
  <img alt="Mockup of New Branch with a start and New Tag" src="mockups/tags-light.svg">
</picture>
