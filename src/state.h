/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_STATE_H
#define ORCINUSGIT_STATE_H

#include <KConfigGroup>
#include <KSharedConfig>

/// What the plugin remembers by itself: columns, sizes, what is shown. Not settings.
inline KConfigGroup stateGroup(const QString &name)
{
    return KSharedConfig::openStateConfig(QStringLiteral("orcinus-gitstaterc"))->group(name);
}

#endif
