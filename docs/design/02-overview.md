<!--
SPDX-FileCopyrightText: 2026 Orcinus contributors
SPDX-License-Identifier: CC0-1.0
-->

# 2. The overview

## TortoiseGit

*Check for Modifications* opens the window *Working Tree*: the file list without check boxes. Below it:
*Show unversioned files*, *Show ignored files*, *Show whole project*, a line with statistics, and the
buttons *Save unified diff*, *Stash*, *Commit*, *Refresh*, *OK*. F5 refreshes.

![TortoiseGit: the window Working Tree](reference/tortoisegit-repostatus.png)

## Orcinus

Two forms of the same thing.

**The panel** is for a glance while working. Narrow: file name, folder, status.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/panel-dark.svg">
  <img alt="Mockup of the Git panel: branch, buttons, changed files, last commits" src="mockups/panel-light.svg">
</picture>

- On top the branch with its menu, and the commits to push and to pull.
- Then *Commit*, *Pull*, *Push*, *Sync* with text; the rest is in the *Git* menu.
- The file list in its compact form, always of the whole repository.
- *Open the overview…* and the total of changed lines.
- The last commits with the labels of branches, colored as in TortoiseGit's log: the current branch red,
  remote branches peach. A double click opens the log.

**The window *Working Tree*** is for looking closely. It opens from the panel, the *Git* menu and the context
menu (*Git Check for Modifications…*).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/overview-dark.svg">
  <img alt="Mockup of the window Working Tree with the file list and its menu" src="mockups/overview-light.svg">
</picture>

- Opened on a folder it shows that folder, with *Show whole project* to widen it, as in TortoiseGit.
- Not modal: it stays open next to Orcinus and refreshes by itself; F5 forces it.
- A filter field, which TortoiseGit does not have here.

Left out: *Save unified diff* (patches are not in scope). *Stash* comes with section 7.

## Open

- Does the panel need the last commits once the log exists? Proposal: yes, but it can be collapsed.
