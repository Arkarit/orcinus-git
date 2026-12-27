/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_DIFFVIEWER_H
#define ORCINUSGIT_DIFFVIEWER_H

#include "gitstatus.h"

class QWidget;

/// Shows the changes of files since the last commit, outside of the commit dialog.
namespace DiffViewer
{
/**
 * @return The graphical program git should use: the one the user set in git (diff.guitool,
 *         diff.tool), otherwise the first one installed of those that fit a KDE desktop. An empty
 *         string if there is none, or if the user does not want one.
 */
QString tool(const QString &root);

/// @return The installed programs of those that fit a KDE desktop, the preferred one first.
QStringList installedTools();

/// @return The graphical program in the user's own git settings (not of a repository), or an empty string.
QString userTool();

/// Saves the program in the user's git settings; an empty @p name removes it there.
/// @return An error, or an empty string.
QString setUserTool(const QString &name);

/// @return The program to resolve conflicts with: the one set in git (merge.tool), otherwise the first one
///         installed of KDiff3 and Meld; empty if there is none.
QString mergeTool(const QString &root);

/// Compares one file in tool(), or shows it as showUnified() if there is none.
void compareWithBase(const QString &root, const GitStatus::Entry &entry, QWidget *window);

/// Opens a window with the changes of the files as text.
void showUnified(const QString &root, const QList<GitStatus::Entry> &entries, QWidget *window);
}

#endif
