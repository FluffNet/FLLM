// Modified by FluffNet LLC, 2026-10-29.
/*
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

#include "core.h"
#include <memory>
#include <QStringList>

// KDE discovery and JSON/Unicode adapters. Rust owns and merges accent tables.
class DiacriticsDataLoader
{
public:
    using Map = std::unique_ptr<FllmDiacritics, decltype(&fllm_diacritics_free)>;
    static Map loadMap(const QStringList &enabledLocales);
    static Map parseJsonContent(const QByteArray &content,const QString &sourceName);
private:
    static Map loadBaseMap();
    static Map loadLocaleMap(const QString &locale);
    static Map parseJsonFile(const QString &filePath);
};
