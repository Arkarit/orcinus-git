<!--
SPDX-FileCopyrightText: 2026 Orcinus contributors
SPDX-License-Identifier: CC0-1.0
-->

# 1. The file list

## TortoiseGit

One list control (`CGitStatusListCtrl`) serves the commit dialog, *Check for Modifications*, *Revert*,
*Resolve* and the log. Check boxes, columns and menu entries are switched per dialog.

![TortoiseGit: the Revert dialog uses the same list, with check boxes](reference/tortoisegit-revert.png)

- **Columns:** Path, Filename, Extension, Status, Lines added, Lines removed, Last Modified, Size, LFS
  Lock Owner. A right click on the header chooses them; the choice is kept per dialog. Shown by default:
  Path, Extension, Status, Lines added, Lines removed; in *Check for Modifications* also Last Modified.
- **Groups:** Modified Files, Untracked Files, Ignored Files; with a merge also Merged Files.
- **Colors:** modified blue, added purple, deleted dark red, conflict bright red, not versioned black.
- **Double click:** the diff. For a conflict: the merge tool.
- **Menu for versioned files:** Compare with base (bold), Show changes as unified diff | Commit, Revert,
  Skip worktree, Assume unchanged, Restore after commit, Show log, Blame, Export, Open, Open with,
  Explore to | Copy to clipboard.
- **Menu for files that are not versioned:** Add, Commit, Open, Delete, Add to ignore list (this name, this
  type, this folder).
- **Menu for conflicts, on top:** Edit conflicts, Resolved, Resolve using "mine", Resolve using "theirs".

## Orcinus

A widget `GitFileList`, used by the panel, the *Working Tree* window, the commit dialog, *Revert* and
later the log. Options: check boxes, compact (for the panel), the columns shown by default.

- Same columns, groups and order. "Filename" is for the compact form: name first, folder dimmed behind.
- The path gets the space that is left; numbers are aligned to the right.
- Colors from the color scheme: link color for modified, visited link for added, negative for deleted,
  negative and bold for conflicts. Deleted files are also struck out, so color is never the only sign.
- An empty group is not shown. Groups can be collapsed; the list remembers that.
- Sorting by each column, within the groups. Ctrl+C copies the relative paths.
- **Double click and Enter:** the diff; in the commit dialog too, although a diff is next to the list. For a file
  that is not versioned: opens it.
- **Space** toggles the check boxes of all chosen files.

The menu, with what is in our scope:

- Versioned: **Compare with Base**, Show Changes as Unified Diff | Commit…, Revert… | Show Log, Open, Open
  With…, Go to Folder | Copy to Clipboard (full paths, relative paths, names)
- Not versioned: Add, Ignore (this name, this type, this folder), Store in Git LFS | Open, Open With…, Show
  in View | Move to Trash | Copy to Clipboard
- Conflict, on top: **Edit Conflicts**, Resolved, Use My Version, Use Their Version

"Go to Folder" (named "Show in View" until 2026-12-24) is TortoiseGit's "Explore to".

**Large repositories:** the list is a model with a view (`QAbstractItemModel`, `QTreeView`), not a tree of
items. The line counts come from a second call (`git diff --numstat`) after the list is already shown.

## Decided

- The external diff program: the one set in git, otherwise an installed one (Kompare, Meld, KDiff3). Without any, our
  own window with the unified diff opens. Later configurable, see [Settings](09-settings.md).

## State

Done (2026-12-18): the list with columns, groups, colors, sorting, check boxes and menu, used by the panel and the commit
dialog. Still to come with their sections: Revert, Show Log, Move to Trash, ignoring a folder, the entries for conflicts and
LFS, line counts for files that are not versioned.
