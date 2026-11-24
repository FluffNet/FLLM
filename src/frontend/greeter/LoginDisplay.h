// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <QStringList>
#include <QVariant>
#include <memory>
// QVariant conversion only; Rust selects the saved setup and fallback.
inline QString loginDisplayName(const QStringList &connected, const QString &fallback, const QVariantList &setups)
{
    QList<FllmText> names;
    for (const auto &name : connected) names.append(rustText(name));
    std::unique_ptr<FllmDisplays, decltype(&fllm_displays_free)> selection{
        fllm_displays_new(names.constData(), size_t(names.size())), fllm_displays_free};
    for (const auto &value : setups) {
        const auto setup = value.toMap();
        QStringList outputs;
        for (const auto &name : setup.value("outputs").toList()) outputs.append(name.toString());
        names.clear();
        for (const auto &name : outputs) names.append(rustText(name));
        const auto primary = setup.value("primary").toString();
        fllm_displays_offer(selection.get(), rustText(primary), names.constData(), size_t(names.size()));
    }
    return qtText(fllm_displays_result(selection.get(), rustText(fallback)));
}
