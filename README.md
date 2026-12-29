<!--
SPDX-FileCopyrightText: 2026 Orcinus contributors
SPDX-License-Identifier: CC0-1.0
-->

# orcinus-git

Git integration for the [Orcinus](https://github.com/Arkarit/orcinus) file manager.

**Status:** early development (Orcinus issue [#18](https://github.com/Arkarit/orcinus/issues/18)).
It is built together with Orcinus' plugin API ([#35](https://github.com/Arkarit/orcinus/issues/35)),
which is still a preview: this plugin builds against one exact API version and has to be rebuilt
for every Orcinus version.

## What it does

- Shows the git state of files and folders as overlays (changed, added, not added, ignored, conflict…);
  a folder shows the most important change below it.
- A *Git* menu for the repository of the active view:
  - *Commit…* (also in the context menu): the changed files with check boxes, the diff of each, the
    message, *Amend*, recent messages. It uses the panel if that is visible, otherwise a window that does not
    block Orcinus. Both show the same commit: the message and the check boxes belong to the repository, and the message
    is kept when Orcinus is closed. All changes are checked, files that are not versioned yet are not; checking one
    adds it. Git's staging area is not shown; if you staged a part of a file in a terminal, the file
    is partially checked and only that part is committed. It also concludes a merge: check the files
    whose conflicts you have resolved.
  - *Fetch*, *Pull* and *Push* run in the background with progress and cancel in the desktop's job
    list; if one fails, a dialog shows git's output. *Push* offers to publish a branch that is not on
    the remote repository yet and never forces. *Pull* merges or rebases as set in git
    (`pull.rebase`, `pull.ff`).
  - *Branches*: switch, create (at the current commit, a branch or a tag), delete; *New Tag…*, optionally pushed. Git refuses to switch if local changes would be lost; the error then offers
    *Stash and Switch*.
  - *Stash*: *Stash Changes…* (also in the context menu of files and folders) puts the changes of all or of chosen files
    aside; *Pop* brings the newest stash back; *Stash List…* shows what is in each of them, applies and deletes them.
  - *Branches → Merge…*: choose a branch, see how many commits it brings, optionally without fast forward or as one
    squashed change. While a merge with conflicts is in progress, the panel says so and offers *Abort Merge*.
  - *Show Log…*: the commits with branches and tags, the whole message and the changed files; for the repository or one
    file or folder (context menu), with a filter, all branches, and a menu to create a branch or a tag at a commit, switch
    to it, revert it, and compare or save the files of a commit.
  - Conflicts: *Edit Conflicts…* (the merge program set in git, otherwise KDiff3 or Meld), *Use Mine* or
    *Use Theirs*, *Mark as Resolved*; in the context menu of the view and of the panel. The suggested commit message
    lists how each conflict was resolved.
- The context menu of the view has *Git Commit…* and a submenu *Git* with what fits the chosen items; the file list of the
  panel has the same entries:
  - *Revert…*: a window with the changed files and their diff; the checked ones get the state of the last commit back.
    What they are now goes to the trash first, so nothing is lost. Added files stay on the disk unless *Delete added files*
    is checked.
  - *Undo Add* for added files, *Stop Versioning (Keep File)* for the others: git forgets them, they stay on the disk.
    It can ignore them as well.
  - *Add*, *Ignore* and *Ignore All \*.type* for files that are not added yet. The last two write to the `.gitignore` in
    the root.
- A *Git* panel (*Panels* menu): branch, commits to push and to pull, the changed files, and the parts *Diff*, *Commit*
  and *Last Commits* (with their branches and tags), which can be collapsed. If it is wide, the files and the diff are next
  to the rest. A double click compares a file with the last commit, in the diff
  program set in git or an installed one (Kompare, Meld, KDiff3; see the settings); the context menu has more.
- The panel is linked with the file view: files selected in one are selected in the other. The view expands the folders
  down to the file; the settings of the panel can also let it collapse them again or go to the folder instead. The link button in the
  panel switches this off. The check boxes are never changed by it.
- *Check for Modifications…* (*Git* menu, context menu, panel): the same files in a window of their own,
  with more columns, a filter, and optionally the ignored files.

- Settings: *Configure Orcinus → Plugins → Git* (diff program, double click, commit dialog)
  and *Configure Orcinus → Panels → Git* (the link with the file view, the last commits).

- Git LFS: if a file belongs to Git LFS by `.gitattributes`, but LFS is not set up or not installed, *Commit* and *Add*
  stop and offer to set it up. Otherwise git would commit it in full size without an error. *Push* warns if the repository has a
  `pre-push` hook of its own that does not run Git LFS, because the content of the files would not be uploaded.
  Large files without a rule (from 50 MiB, a setting) get a warning, with a button that stores all files of this type in Git LFS.
  The job list shows the progress of uploads and downloads, and the panel offers to download files that are only pointers.
  The context menu stores all files of a type in Git LFS, and locks and unlocks files; *Show Locks…* lists the locks of everybody.

Not included yet: continuing a rebase.

It is one plugin module in the namespace `orcinus/plugins`, with a version control plugin (states,
context menu) and a window plugin (menu and panel). Orcinus uses it before Dolphin's
version control plugins, so it replaces Dolphin's Git plugin in Orcinus. Dolphin itself never
loads it.

## Building

Needs Qt 6, KDE Frameworks 6 (ColorScheme, Config, CoreAddons, I18n, KIO, WidgetsAddons), git, and the Orcinus plugin SDK (Orcinus
configured with `-DWHALE_INSTALL_PLUGIN_SDK=ON` and installed):

```bash
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=<orcinus prefix> -DCMAKE_INSTALL_PREFIX=<orcinus prefix>
cmake --build build
ctest --test-dir build
cmake --install build
```

Then restart Orcinus. The plugin is enabled by default; *Configure Orcinus → Plugins* turns it off.

When updating from a build before 2026-12-12, delete the old module
`<plugin dir>/orcinus/vcs/orcinus_git.so`.

### System-wide install (developer helper)

For an Orcinus installed under `/usr` without the SDK, `./global-install-orcinus-git.sh` builds
in `../build-orcinus-git-system` against the SDK in `ORCINUS_SDK_PREFIX` (default
`../install-whale`), checks that its plugin API version matches the installed Orcinus, and
installs with sudo. Orcinus' `global-install-all.sh` installs both together. `./global-uninstall-orcinus-git.sh` removes it again. Both assume
Debian/Ubuntu on x86_64.

## License

GPL-2.0-or-later, see `LICENSES/`.
