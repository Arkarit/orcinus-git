/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_GITPUSH_H
#define ORCINUSGIT_GITPUSH_H

class QString;
class QWidget;

/// Pushes the current branch in the background. Asks first if it is not on a remote repository yet.
/// @param window For questions and errors; may be null.
void startPush(const QString &root, QWidget *window);

/// Downloads the content of the files that are only pointers of Git LFS. Sets it up if needed.
void startLfsDownload(const QString &root, QWidget *window);

#endif
