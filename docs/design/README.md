<!--
SPDX-FileCopyrightText: 2026 Orcinus contributors
SPDX-License-Identifier: CC0-1.0
-->

# Design of orcinus-git

The model is [TortoiseGit](https://tortoisegit.org/): widespread, proven, and made for people who
know what they want to do, but not how git does it. Where it has a solution for something in our
scope, we take it, with its wording and its order. Where we differ, the reason is listed below.

Everyday work comes first. The command line stays available for everything else.

## Sections

Each document says how TortoiseGit does it, how we do it, and what is open.

1. [The file list](01-file-list.md): the one list that all the others use
2. [The overview](02-overview.md): the panel and the *Working Tree* window
3. [Committing](03-commit.md): the window and the panel, with choosing single changes of a file
4. [Git LFS](04-lfs.md): required for game projects
5. [Add, ignore, revert, delete](05-file-actions.md)
6. [Fetch, pull, push, sync](06-sync.md)
7. [Branches, merge, conflicts](07-branches.md)
8. [The log](08-log.md)
9. [Settings](09-settings.md): what has to be configurable

Sections 1 to 4 have mockups. They show layout and wording; the real widgets follow the user's
style and colors. `mockups/generate.py` draws them.

## Principles

- **No staging area.** The user chooses what to commit with check boxes.
- **Nothing gets lost silently.** What can destroy work asks first, or moves files to the trash.
- **Say what happens, not how git calls it.** Git's own output is there when something fails.
- **One list, one menu.** A file looks the same and offers the same actions everywhere.
- **Keep out of the way.** Nothing shows outside of repositories.

## Where we differ from TortoiseGit

- **Committing also works in the panel**, with the same state as the window.
- **The diff is always visible in the commit window**, not behind *View Patch*: that is where single
  changes are chosen. TortoiseGit has only *Restore after commit* and an experimental staging mode
  for this; the model here is TortoiseHg.
- **The overlays are those of Orcinus** (orange for changed files), not the red exclamation mark. They
  are the same for all version control plugins.
- **A panel next to the view.** The Windows Explorer has no room for one, Orcinus does.
- **Text in the context menu** starts with "Git" instead of being in a submenu *TortoiseGit*, as long as
  there are only a few entries. With section 5 they move to a submenu *Git*.

## Not in scope

Submodules, rebase, bisect, patches, changelists, bug trackers, blame, the revision graph, worktrees.
An operation in progress that we do not support (e.g. a rebase) is shown, and nothing is offered that
would disturb it.

## Order of the work

1. The file list, then the panel and the *Working Tree* window with it
2. Committing: one content for the window and the panel, then the LFS safeguards, then single changes
3. Revert and delete
4. LFS: tracking and locks
5. Sync, branches and merge, log

The LFS safeguards come early because without them a commit can do lasting damage.

## Sources

- [TortoiseGit manual](https://tortoisegit.org/docs/tortoisegit/) and
  [source code](https://gitlab.com/tortoisegit/tortoisegit) (dialogs, columns, menus), December 2026
- [TortoiseHg manual: Commit](https://tortoisehg.readthedocs.io/en/latest/commit.html)
- [Git LFS manual pages](https://github.com/git-lfs/git-lfs/tree/main/docs/man) and
  [specification](https://github.com/git-lfs/git-lfs/blob/main/docs/spec.md)

The pictures in `reference/` are from the manuals of TortoiseGit (GPLv2) and TortoiseHg (GPLv2).
