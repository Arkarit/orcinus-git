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

Done: *Git Add*, *Git Ignore*, *Git Ignore All \*.type*.

- **Revert…** with the dialog of TortoiseGit. The changed files go to the trash first (`KIO::trash`); if that fails,
  nothing is reverted. Deleted files come back, renamed ones get their old name.
- **Undo Add** for added files, and **Stop Versioning (Keep File)** for all others: two names, because TortoiseGit's
  single one is hard to understand. The second one offers to ignore the file as well.
- **Ignore** writes to the `.gitignore` of the root, without a dialog. *Ignore This Folder* is added.
- **Move to Trash** is Orcinus' own action.
- With these, the entries move to a submenu *Git*; *Git Commit…* stays in the main context menu.
