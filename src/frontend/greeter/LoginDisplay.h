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
    for (const auto &value : setups) {
        const auto setup = value.toMap();
        QSet<QString> names;
        for (const auto &name : setup.value("outputs").toList()) names.insert(name.toString());
        const auto primary = setup.value("primary").toString();
        if (names == available && available.contains(primary)) return primary;
    }
    return available.contains(fallback) ? fallback : connected.value(0);
}
