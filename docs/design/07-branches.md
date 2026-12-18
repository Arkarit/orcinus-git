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

Done: the *Branches* menu to switch, create and delete.

- **New Branch…** gets the base (current commit, branch, tag) and *Switch to the new branch*, on by default.
- **Merge…**: choose the branch, see how many commits it brings, *No fast forward* and *Squash*. If files are changed
  but not committed, it recommends to commit first, as the manual of TortoiseGit does.
- **Conflicts** are the first group in the file list. *Edit Conflicts* starts the merge tool of git (`merge.tool`),
  otherwise KDiff3 or Meld. *Use My Version* and *Use Their Version* are there for binary files above all; the menu names
  the branches, since "mine" and "theirs" are easily mixed up.
- **Abort Merge** in the panel while a merge is in progress; asks first.
- **Stash**: *Put Changes Aside…* and *Bring Back*. If switching the branch fails because of local changes, the error offers
  this.

## Open

- Tags: only to choose as a base, or also to create? Proposal: create as well, the dialog is the same.
