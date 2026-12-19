<!--
SPDX-FileCopyrightText: 2026 Orcinus contributors
SPDX-License-Identifier: CC0-1.0
-->

# 4. Git LFS

Games have large binary files: textures, models, sound, scenes. Git itself cannot handle them well, so
such projects use [Git LFS](https://git-lfs.com/): git stores a small text file (the pointer), the content
goes to a separate storage. **Without LFS that works, the plugin is of no use for these projects.**

## What already works by itself

LFS hooks into git as a filter and as hooks. Everything that goes through `git add`, `git commit`,
`git switch`, `git pull` and `git push` uses it, also the commit dialog with its ways to commit. Adding and committing
were checked with the real `git-lfs` 3.7.1 (2026-12-19). The package of Debian and Ubuntu sets the filter up for the whole
system, and `git-lfs` installs its hooks in a repository by itself when the first file is added.

## What goes wrong without support

1. **LFS is not set up, and nobody notices.** If `.gitattributes` says `*.psd filter=lfs`, but the filter is
   not configured (`git lfs install` never ran), git commits the file in full size, **without an error**. It
   stays in the history for good, and many servers refuse the push.
2. **`git-lfs` is not installed, but configured.** Then adding fails with "external filter … failed 127".
   Correct, but nobody understands it.
3. **The diff shows the pointer**: changed `oid` and `size` lines instead of "this picture is different".
   "Lines added 2, removed 2" is wrong as well.
4. **Pointers instead of content** in the folder, if the repository was cloned without LFS.
5. **The repository has its own `pre-push` hook.** Then `git-lfs` does not install its hook. Adding and
   committing work, but a push uploads only the pointers, and the content is missing for everybody else.
6. **Files that were staged before LFS was set up** stay in the index in full size, as git considers them up to date. A
   commit of the index, e.g. of a merge, stores them like this.
7. **No progress:** `git-lfs` is silent when its output is not a terminal. A push of gigabytes looks stuck.

## TortoiseGit

It leaves the setup and the tracking to the command line, and supports locks:

- *TortoiseGit → LFS → Lock, Unlock, Locks*: the last one lists all locks; unlocking a file of somebody else
  offers *Force unlock*.
- A column *LFS Lock Owner* in the file list.

## Orcinus

We take over the locks and add what protects the user.

### Safeguards (first, together with the commit dialog)

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/commit-lfs-dark.svg">
  <img alt="Mockup of the commit dialog: LFS is not set up in the repository" src="mockups/commit-lfs-light.svg">
</picture>

- **Before a commit** the dialog checks the chosen files (`git check-attr filter`). If one belongs to LFS,
  but LFS is not set up, the commit is blocked, with the button *Set Up LFS* (`git lfs install --local`). If
  `git-lfs` is missing, it says which package to install. The same check protects *Git Add*.
- **Files staged in full size earlier** are staged again as pointers when they are committed (`git add --renormalize`). If only a
  part of such a file was staged, the commit stops with an explanation.
- **A `pre-push` hook that does not call `git-lfs`**: a note before the commit, and *Push* stops as long as LFS is in
  use. We never replace or change the hook of somebody else; the message names the line to add. *Push Anyway* is there
  because hook managers may run LFS in a way that the text of the hook does not show. A missing hook is installed.
- **A large file without an LFS rule** (from 50 MiB, a setting; GitHub refuses files over 100 MiB): a warning, with the offer
  to store this type in LFS. This does not block. The changed `.gitattributes` is checked for the same commit. Versioned files of
  this type count as changed from then on, so they move with the next commit; the tool tip says so.
- **LFS files in the diff**: "Binary file in Git LFS, 180 MB → 212 MB", later with a preview for pictures. Line counts
  stay empty; git is not asked for them, because it would hash each changed LFS file.
- **Progress** of uploads and downloads in the job list (`GIT_LFS_FORCE_PROGRESS=1`; `git-lfs` writes it to the standard
  output), with the amount and the speed.
- **Files that are only pointers**: the panel says "12 files are not downloaded" with *Download*
  (`git lfs pull`, after the setup if needed: without it the command succeeds, but leaves the pointers). The note is left out if
  `lfs.fetchinclude` or `lfs.fetchexclude` is set, as the user has chosen then.

### Tracking

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="mockups/lfs-menu-dark.svg">
  <img alt="Mockup of the context menus for Git LFS" src="mockups/lfs-menu-light.svg">
</picture>

- *Store All \*.psd in Git LFS* for binary files without a rule: sets LFS up if needed, then
  `git lfs track`. The change of `.gitattributes` shows up as a change to commit; a new one is added. For versioned files the
  entry is only there if the repository uses LFS already.
- If `.gitattributes` has changed, but is left out of a commit with LFS files, there is a note.
- For a file that is versioned already, the rule holds only from the next change on; the history keeps its
  size. The dialog says so. Rewriting the history (`git lfs migrate`) stays on the command line.

### Locks

Binary files cannot be merged. Two people working on the same scene means that one loses the work, so teams
lock such files.

- *LFS → Lock, Unlock, Show Locks…*, as in TortoiseGit. The menu shows up only if LFS is in use.
- The column *LFS Lock Owner*, and a lock in the panel for files locked by others.
- Files marked as `lockable` are read-only until they are locked; `git-lfs` does that. When saving fails for
  this reason the user is in another program, so the menu entry *Lock* has to be easy to find.
- *Show Locks…* lists file, owner and time; *Force Unlock* asks first and names the owner.
- Lock information comes from the server, in the background and without any question for a password: when a repository with `lockable`
  files is shown, at most every five minutes, and again after a fetch, pull or push. Offline, the last known state stays.
- **`git lfs locks --verify --json` hides errors:** without a connection it succeeds with an empty list, as if nothing was locked.
  So we ask without `--json`, which reports the error, and then read the details of this answer with `--verify --cached --json`.
- The commit window and the panel show a note if a checked file is locked by somebody else.
- Not every server supports locks. Then locking shows the message of `git-lfs`, and *Show Locks…* the reason.

## State

Done (2026-12-19): the block of *Commit* and *Git Add* with *Set Up LFS*, and the repair of files staged in full size, the
`pre-push` hook, the diff, large files, progress and missing files, the entry to
store a type, and the locks (checked with GitHub). Open: previews of pictures in the diff.

## Tests

- In the test suite: the safeguards and the display, with a stand-in filter, so no `git-lfs` is needed.
- With the real `git-lfs`, skipped if it is missing: commit, push to and pull from a local folder, a clone that
  has only pointers, progress.
- Locks need a server: `testRealLocks` runs if `ORCINUS_GIT_LFS_CLONE` is a clone with a lockable `level.psd`. Locks of others are only
  tested with the stand-in.

## Open

- Offer rules for a whole engine at once (Unity, Unreal, Godot)? Useful for new projects; later.
