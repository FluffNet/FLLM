// Modified by FluffNet LLC, 2026-10-30.
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QSet>
#include <QStringList>
#include <QVariant>

inline QVariantMap loginDisplaySetup(const QStringList &connected, const QVariantList &setups)
{
    const QSet<QString> available(connected.begin(), connected.end());
    QVariantMap preferred;
    int bestOverlap = 0;
    int bestDifference = 0;
    for (const auto &value : setups) {
        const auto setup = value.toMap();
        QSet<QString> names;
        for (const auto &name : setup.value("outputs").toList()) names.insert(name.toString());
        const auto primary = setup.value("primary").toString();
        if (!available.contains(primary)) continue;
        if (names == available) return setup;
        // During wake/hotplug the connected set can be incomplete, or contain
        // a new output. Keep the closest saved setup's primary when present.
        const int overlap = int((names & available).size());
        const int difference = int(names.size() + available.size()) - 2 * overlap;
        if (overlap > bestOverlap || (overlap == bestOverlap && difference < bestDifference)) {
            preferred = setup;
            bestOverlap = overlap;
            bestDifference = difference;
        }
    }
    return preferred;
}

inline QString loginDisplayName(const QStringList &connected, const QString &fallback, const QVariantList &setups)
{
    const auto preferred = loginDisplaySetup(connected, setups);
    if (!preferred.isEmpty()) return preferred.value("primary").toString();
    return connected.contains(fallback) ? fallback : connected.value(0);
}
