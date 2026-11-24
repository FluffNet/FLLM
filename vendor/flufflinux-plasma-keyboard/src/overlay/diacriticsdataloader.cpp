// Modified by FluffNet LLC, 2026-10-29.
/*
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "diacriticsdataloader.h"

#include "logging.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <algorithm>
#include <QStandardPaths>

using namespace Qt::StringLiterals;
static const QString kDataSubPath = u"plasma/keyboard/diacritics/"_s;
static DiacriticsDataLoader::Map emptyMap()
{
    return {fllm_diacritics_new(),fllm_diacritics_free};
}

DiacriticsDataLoader::Map DiacriticsDataLoader::loadMap(const QStringList &enabledLocales)
{
    auto base=loadBaseMap();
    if (enabledLocales.isEmpty()) return base;
    auto result=emptyMap();
    for (const auto &locale : enabledLocales) {
        auto map=loadLocaleMap(locale);
        fllm_diacritics_merge(result.get(),map.get());
    }
    fllm_diacritics_merge(result.get(),base.get());
    return result;
}

DiacriticsDataLoader::Map DiacriticsDataLoader::loadBaseMap()
{
    const auto path=QStandardPaths::locate(QStandardPaths::GenericDataLocation,kDataSubPath+u"base.json"_s);
    if (!path.isEmpty()) {
        auto result=parseJsonFile(path);
        if (fllm_diacritics_size(result.get())) return result;
    }
    return parseJsonFile(u":/diacritics/base.json"_s);
}

DiacriticsDataLoader::Map DiacriticsDataLoader::loadLocaleMap(const QString &locale)
{
    const auto path=QStandardPaths::locate(QStandardPaths::GenericDataLocation,kDataSubPath+locale+u".json"_s);
    return path.isEmpty() ? emptyMap() : parseJsonFile(path);
}

DiacriticsDataLoader::Map DiacriticsDataLoader::parseJsonFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(PlasmaKeyboard) << "DiacriticsDataLoader: Cannot open file:" << path;
        return emptyMap();
    }
    // Cap the actual read too, including a file that grows after size().
    return parseJsonContent(file.read(1048577),path);
}

DiacriticsDataLoader::Map DiacriticsDataLoader::parseJsonContent(const QByteArray &content,const QString &source)
{
    auto result=emptyMap();
    if (!fllm_diacritics_file_allowed(size_t(content.size()),1)) {
        qCWarning(PlasmaKeyboard) << "DiacriticsDataLoader: Oversized data:" << source;
        return result;
    }
    QJsonParseError error;
    const auto document=QJsonDocument::fromJson(content,&error);
    const auto root=document.object();
    if (error.error != QJsonParseError::NoError || !fllm_diacritics_file_allowed(size_t(content.size()),root.value("version").toInt())) {
        qCWarning(PlasmaKeyboard) << "DiacriticsDataLoader: Invalid JSON or version:" << source;
        return result;
    }
    const auto rows=root.value("map").toObject();
    for (auto row=rows.constBegin();row!=rows.constEnd();++row) {
        for (const auto &value : row.value().toArray()) {
            const auto candidate=value.toString();
            const bool printable=std::all_of(candidate.cbegin(),candidate.cend(),[](QChar c){return c.isPrint();});
            fllm_diacritics_add(result.get(),rustText(row.key()),rustText(candidate),printable);
        }
    }
    return result;
}
