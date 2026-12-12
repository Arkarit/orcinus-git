/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "diffhighlighter.h"

#include <KColorScheme>

namespace
{
enum BlockState {
    Header, ///< "diff --git", "index", "---", "+++": before the first hunk
    Hunk,
};
}

DiffHighlighter::DiffHighlighter(QTextDocument *document)
    : QSyntaxHighlighter(document)
{
}

void DiffHighlighter::highlightBlock(const QString &text)
{
    const KColorScheme scheme(QPalette::Active, KColorScheme::View);
    QTextCharFormat format;
    int state = previousBlockState() == Hunk ? Hunk : Header;
    if (text.startsWith(QLatin1String("diff "))) {
        state = Header;
    } else if (text.startsWith(QLatin1String("@@"))) {
        state = Hunk;
    }
    setCurrentBlockState(state);

    if (text.startsWith(QLatin1String("@@"))) {
        format.setForeground(scheme.foreground(KColorScheme::LinkText));
    } else if (state == Header) {
        format.setForeground(scheme.foreground(KColorScheme::InactiveText));
    } else if (text.startsWith(QLatin1Char('+'))) {
        format.setForeground(scheme.foreground(KColorScheme::PositiveText));
        format.setBackground(scheme.background(KColorScheme::PositiveBackground));
    } else if (text.startsWith(QLatin1Char('-'))) {
        format.setForeground(scheme.foreground(KColorScheme::NegativeText));
        format.setBackground(scheme.background(KColorScheme::NegativeBackground));
    } else {
        return;
    }
    setFormat(0, int(text.size()), format);
}

#include "moc_diffhighlighter.cpp"
