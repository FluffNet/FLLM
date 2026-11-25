// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <QDir>
#include <QStringList>
#include <memory>
// Qt path normalization and locale collation only; discovery/storage is Rust.
inline QStringList configurationSources(const QString &directory)
{
    if (directory.isEmpty()) return {};
    const auto path = QDir(directory).absolutePath();
    std::unique_ptr<FllmConfigSources, decltype(&fllm_config_sources_free)> sources(
        fllm_config_sources_new(rustText(path), [](FllmText a, FllmText b) -> int32_t {
            return QString::localeAwareCompare(qtText(a), qtText(b));
        }), fllm_config_sources_free);
    QStringList result;
    for (size_t i=0; i<fllm_config_sources_count(sources.get()); ++i)
        result.append(qtText(fllm_config_sources_at(sources.get(), i)));
    return result;
}
