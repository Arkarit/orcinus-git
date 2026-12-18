<!--
SPDX-FileCopyrightText: 2026 Orcinus contributors
SPDX-License-Identifier: CC0-1.0
-->

# 6. Fetch, pull, push, sync

## TortoiseGit

*Pull*, *Fetch* and *Push* each have a dialog with the remote, the branch and all options.

![TortoiseGit: the push dialog](reference/tortoisegit-gitpush.png)

*Sync* brings them together: local and remote branch, the buttons, and tabs with the incoming and outgoing
commits and their files. Before a push one sees what will be pushed.

![TortoiseGit: the sync dialog](reference/tortoisegit-gitsync.png)

## Orcinus

- **Pull, Push and Fetch work at once**, with the settings of the branch. This is what happens nearly always, and
  it exists already. *Push* asks only to publish a new branch.
- **Sync…** is the place for everything else: choose the branch and the remote, see *Incoming* and *Outgoing* commits
  with the file list below, then pull or push.
- **Force push** only there, only as "force with lease" ("may discard known changes"), and with a question.
  The variant that discards unknown changes stays on the command line.
- **If a push is rejected** because the remote has new commits, the error offers *Pull* directly.
- **Progress** in the job list of the desktop, including LFS.
- *Autoload Putty Key* has no equivalent; keys are the matter of the SSH agent.

## Open

- Should the panel fetch by itself now and then, so `↓` is up to date? Proposal: an option, off by default.
