/*
 *  SPDX-FileCopyrightText: 2019 Kevin Ottens <kevin.ottens@enioka.com>
 *  SPDX-FileCopyrightText: 2020 David Redondo <kde@david-redondo.de>
 *  SPDX-FileCopyrightText: 2025 Oliver Beard <olib141@outlook.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <limits>

#include <QCollator>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QTextStream>

#include <KPackage/Package>
#include <KPackage/PackageLoader>

#include "config.h"

#include "plasmaloginsettings.h"

static void addDirectoryToConfig(KSharedConfig::Ptr config, const QDir &dir)
{
    const auto entryInfoList = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::LocaleAware);

    QStringList sources;

    for (const QFileInfo &fi : entryInfoList) {
        sources << fi.absoluteFilePath();
    }

    config->addConfigSources(sources);
}

PlasmaLoginSettings &PlasmaLoginSettings::getInstance()
{
    // KConfig appends sources; repeating setup on every getter grows its
    // retained source stack and reparses all previous copies. The framework
    // singleton and its original source closure are constructed together once.
    static const auto config = [] {
        auto config = KSharedConfig::openConfig(QStringLiteral(PLASMALOGIN_CONFIG_FILE), KConfig::NoGlobals);

        QDir plasmaLoginSystemConfigDir(QStringLiteral(PLASMALOGIN_CONFIG_DIR));
        if (plasmaLoginSystemConfigDir.exists()) {
            addDirectoryToConfig(config, plasmaLoginSystemConfigDir);
        }

        config->addConfigSources({QStringLiteral(PLASMALOGIN_SYSTEM_CONFIG_FILE)});

        QDir plasmaLoginConfigDir(QStringLiteral(PLASMALOGIN_SYSTEM_CONFIG_DIR));
        if (plasmaLoginConfigDir.exists()) {
            addDirectoryToConfig(config, plasmaLoginConfigDir);
        }
        return config;
    }();

    static PlasmaLoginSettings instance(config);
    return instance;
}

PlasmaLoginSettings::PlasmaLoginSettings(KSharedConfig::Ptr config, QObject *parent)
    : PlasmaLoginSettingsBase(config)
{
    setParent(parent);

    getUids();
    getWallpaperPlugins();
}

PlasmaLoginSettings::~PlasmaLoginSettings()
{
}

void PlasmaLoginSettings::getUids()
{
    if(!fllm_settings_catalog_ids(m_catalog.get(),rustText(QStringLiteral(LOGIN_DEFS_PATH))))
        qWarning()<<"Failed to determine min/max uid";
}

void PlasmaLoginSettings::getWallpaperPlugins()
{
    fllm_settings_catalog_clear(m_catalog.get());
    const auto packages=KPackage::PackageLoader::self()->listPackages(QStringLiteral("Plasma/Wallpaper"));
    for(const auto &package:packages) {
        const auto name=package.name(),id=package.pluginId();
        fllm_settings_catalog_add(m_catalog.get(),rustText(name),rustText(id));
    }
    fllm_settings_catalog_sort(m_catalog.get());
}

unsigned int PlasmaLoginSettings::minimumUid() const
{
    return fllm_settings_catalog_uid(m_catalog.get(),false);
}

unsigned int PlasmaLoginSettings::maximumUid() const
{
    return fllm_settings_catalog_uid(m_catalog.get(),true);
}

QList<WallpaperInfo> PlasmaLoginSettings::availableWallpaperPlugins() const
{
    QList<WallpaperInfo> result;
    for(size_t i=0;i<fllm_settings_catalog_count(m_catalog.get());++i)
        result.append({qtText(fllm_settings_catalog_text(m_catalog.get(),i,false)),qtText(fllm_settings_catalog_text(m_catalog.get(),i,true))});
    return result;
}

#include "moc_plasmaloginsettings.cpp"
