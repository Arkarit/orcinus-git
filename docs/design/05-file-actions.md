<!--
SPDX-FileCopyrightText: 2026 Orcinus contributors
SPDX-License-Identifier: CC0-1.0
-->

# 5. Add, ignore, revert, delete

## TortoiseGit

- **Add** is in the context menu of files that are not versioned. On a folder a dialog lists all of its new files.
- **Add to ignore list**: this name, or this type. A dialog asks whether the rule holds only here or in all
  folders below, and where to write it (the `.gitignore` of the root or of the folder, or `.git/info/exclude`).
- **Revert** shows the file list with check boxes, so nothing is reverted by accident. The old state of the
  files goes to the recycle bin.
- **Delete (keep local)** stops versioning a file, but leaves it on disk; for an added file this is the way to
  take the *Add* back.
- **Delete** of files that are not versioned moves them to the recycle bin.

## Orcinus

Done: *Add*, *Ignore*, *Ignore All \*.type* (2026-12-19); *Revert…*, *Undo Add*, *Stop Versioning*, the submenu *Git*
(2026-12-27).

- **Revert…** with the dialog of TortoiseGit, always, also for one file: its diff shows what is lost. On a folder it
  lists the changed files below it, on the root of the working tree all of them. The changed files go to the trash first (`KIO::trash`); if that fails, nothing is
  reverted. Deleted files come back, renamed ones get their old name, a partly staged file gets the state of the last
  commit. Added files stay on the disk as untracked files unless *Delete added files* is checked. Whole files only;
  single changes follow together with those of the commit dialog.
- **Undo Add** for added files, and **Stop Versioning (Keep File)** for all others: two names, because TortoiseGit's
  single one is hard to understand. The second one offers to ignore the file as well.
- **Ignore** writes to the `.gitignore` of the root, without a dialog. *Ignore This Folder* is added.
- **Move to Trash** is Orcinus' own action.
- With these, the entries move to a submenu *Git*; *Git Commit…* stays in the main context menu.
  *Check for Modifications…* moves as well. Only what fits the chosen files is shown, and the file list of the panel
  has the same entries.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/revert-dark.svg">
  <img alt="Mockup of the Revert dialog" src="mockups/revert-light.svg">
</picture>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/git-menu-dark.svg">
  <img alt="Mockup of the submenu Git in the context menu" src="mockups/git-menu-light.svg">
</picture>
