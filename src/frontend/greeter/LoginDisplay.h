// Modified by FluffNet LLC, 2026-10-30.
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QSet>
#include <QStringList>
#include <QVariant>

inline QString loginDisplayName(const QStringList &connected, const QString &fallback, const QVariantList &setups)
{
    const QSet<QString> available(connected.begin(), connected.end());
    QString preferred;
    int bestOverlap = 0;
    int bestDifference = 0;
    for (const auto &value : setups) {
        const auto setup = value.toMap();
        QSet<QString> names;
        for (const auto &name : setup.value("outputs").toList()) names.insert(name.toString());
        const auto primary = setup.value("primary").toString();
        if (!available.contains(primary)) continue;
        if (names == available) return primary;
        // During wake/hotplug the connected set can be incomplete, or contain
        // a new output. Keep the closest saved setup's primary when present.
        const int overlap = int((names & available).size());
        const int difference = int(names.size() + available.size()) - 2 * overlap;
        if (overlap > bestOverlap || (overlap == bestOverlap && difference < bestDifference)) {
            preferred = primary;
            bestOverlap = overlap;
            bestDifference = difference;
        }
    }
    if (!preferred.isEmpty()) return preferred;
    return available.contains(fallback) ? fallback : connected.value(0);
}
