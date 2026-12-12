/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_DIFFHIGHLIGHTER_H
#define ORCINUSGIT_DIFFHIGHLIGHTER_H

#include <QSyntaxHighlighter>

/// Colors the added, removed and hunk lines of a unified diff with the colors of the color scheme.
class DiffHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT

public:
    explicit DiffHighlighter(QTextDocument *document);

protected:
    void highlightBlock(const QString &text) override;
};

#endif
