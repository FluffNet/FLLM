// Modified by FluffNet LLC, 2026-10-29.
/*
 *  SPDX-FileCopyrightText: 2014 Martin Gräßlin <mgraesslin@kde.org>
 *  SPDX-FileCopyrightText: 2019 Kevin Ottens <kevin.ottens@enioka.com>
 *  SPDX-FileCopyrightText: 2020 David Redondo <kde@david-redondo.de>
 *  SPDX-FileCopyrightText: 2025 Oliver Beard <olib141@outlook.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <QFile>
#include <QList>
#include <QTemporaryDir>
#include <QTextStream>
#include <QBuffer>
#include <QMetaProperty>
#include <QPointer>
#include "core.h"
#include <memory>

#include <KAuth/ExecuteJob>
#include <KConfigLoader>
#include <KConfigPropertyMap>
#include <KIO/ApplicationLauncherJob>
#include <KLazyLocalizedString>
#include <KLocalizedString>
#include <KPluginFactory>
#include <KService>
#include <KUser>
#include <kauth/action.h>
#include <qdbusunixfiledescriptor.h>

#include "models/sessionmodel.h"
#include "models/usermodel.h"
#include "plasmalogindata.h"
#include "wallpapersettings.h"

#include "kcm.h"

#include "FileText.h"

K_PLUGIN_FACTORY_WITH_JSON(PlasmaLoginKcmFactory, "kcm_plasmalogin.json", registerPlugin<PlasmaLoginKcm>(); registerPlugin<PlasmaLoginData>();)

PlasmaLoginKcm::PlasmaLoginKcm(QObject *parent, const KPluginMetaData &data)
    : KQuickManagedConfigModule(parent, data)
    , m_wallpaperSettings(new WallpaperSettings(this))
{
    setAuthActionName(QStringLiteral("org.kde.kcontrol.kcmplasmalogin.save"));
    registerSettings(&PlasmaLoginSettings::getInstance());

    constexpr const char *url = "org.kde.private.kcms.plasmalogin";
    qRegisterMetaType<QList<WallpaperInfo>>("QList<WallpaperInfo>");
    qmlRegisterAnonymousType<PlasmaLoginSettings>(url, 1);
    qmlRegisterAnonymousType<WallpaperInfo>(url, 1);
    qmlRegisterAnonymousType<WallpaperIntegration>(url, 1);
    qmlRegisterAnonymousType<KConfigPropertyMap>(url, 1);
    qmlRegisterAnonymousType<UserModel>(url, 1);
    qmlRegisterAnonymousType<SessionModel>(url, 1);
    qmlProtectModule(url, 1);

    // Our modules will be checking the Plasmoid attached object when running from Plasma, let it load the module
    constexpr const char *uri = "org.kde.plasma.plasmoid";
    qmlRegisterUncreatableType<QObject>(uri, 2, 0, "PlasmoidPlaceholder", QStringLiteral("Do not create objects of type Plasmoid"));

    connect(&PlasmaLoginSettings::getInstance(), &PlasmaLoginSettings::WallpaperPluginIdChanged, m_wallpaperSettings, &WallpaperSettings::loadWallpaperConfig);
    connect(m_wallpaperSettings, &WallpaperSettings::currentWallpaperChanged, this, &PlasmaLoginKcm::currentWallpaperChanged);
    // Generated KDE property notifications are the bridge; revisions and
    // completion ownership live in Rust, including edits while KAuth is pending.
    auto &settings=PlasmaLoginSettings::getInstance();
    const auto slot=metaObject()->method(metaObject()->indexOfSlot("configurationEdited()"));
    for(int i=0;i<settings.metaObject()->propertyCount();++i) {
        const auto property=settings.metaObject()->property(i);
        if(property.hasNotifySignal())connect(&settings,property.notifySignal(),this,slot,Qt::UniqueConnection);
    }
    connect(m_wallpaperSettings,&WallpaperSettings::currentWallpaperChanged,this,[this] {
        configurationEdited();
        if(auto map=wallpaperConfiguration())connect(map,&KConfigPropertyMap::valueChanged,this,&PlasmaLoginKcm::configurationEdited,Qt::UniqueConnection);
    });
}

void PlasmaLoginKcm::load()
{
    KQuickManagedConfigModule::load();
    m_wallpaperSettings->load();

    updateState();
    Q_EMIT loadCalled();
}

void PlasmaLoginKcm::save()
{
    // We are not allowed to write GUI items to the arg map passed to KAuth, such as QColor
    // which is used in most wallpapers. So instead, we'll have to save a temporary copy of
    // the written-out config and have KAuth update the installed file with its content.

    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        Q_EMIT errorOccurred(QString::fromUtf8(kli18n("Unable to save settings because a temporary directory could not be created.").untranslatedText()));
        return;
    }

    const QString tempFileName = tempDir.path() + QLatin1String("/FLLM.conf");
    KConfig tempConfig(tempFileName, KConfig::SimpleConfig);

    // Write our config
    for (const auto &item : PlasmaLoginSettings::getInstance().items()) {
        if (!item->isDefault()) {
            tempConfig.group(item->group()).writeEntry(item->key(), item->property());
        }
    }

    // Write wallpaper config
    const QString wallpaperPluginId = PlasmaLoginSettings::getInstance().wallpaperPluginId();
    for (const auto item : m_wallpaperSettings->wallpaperSkeleton()->items()) {
        if (item->isDefault()) {
            continue;
        }

        tempConfig.group(QLatin1String("Greeter"))
            .group(QLatin1String("Wallpaper"))
            .group(wallpaperPluginId)
            .group(QLatin1String("General"))
            .writeEntry(item->key(), wallpaperConfiguration()->value(item->key()));
    }
    QVariantMap args;

    // For image wallpapers we want to copy the user-set image
    auto imageWallpaperGroup = tempConfig.group("Greeter").group("Wallpaper").group("org.kde.image");
    if (imageWallpaperGroup.exists()) {
        // PreviewImage is a supposedly transient state for previewing, we don't want to save this to disk
        imageWallpaperGroup.group("General").deleteEntry("PreviewImage");

        // Copy the original image to somewhere the greeter can read it
        const QUrl imageUri = QUrl(imageWallpaperGroup.group("General").readEntry("Image")).adjusted(QUrl::StripTrailingSlash);
        if (imageUri.isLocalFile()) {
            const auto wallpapers=syncWallpaper(imageUri);
            if(wallpapers.isEmpty())return;
            args.insert(wallpapers);

            QUrl adjustedUri = QUrl();
            adjustedUri.setScheme(QStringLiteral("file"));
            adjustedUri.setPath(KUser("flufflinuxlogin").homeDir() + "/wallpapers/" + imageUri.fileName());
            adjustedUri.setFragment(imageUri.fragment());
            imageWallpaperGroup.group("General").writeEntry("Image", adjustedUri);
        }
    }

    // Write our temporary saved config to be read back into auth helper args
    // NOTE: If the config ends up empty, then sync won't write the file and
    //       we'd trip up on that later
    const bool configHasContent = tempConfig.isDirty();
    if (configHasContent) {
        tempConfig.sync();
    }

    // Read our temporary saved config into auth helper args
    QString config;
    if (configHasContent) {
        std::unique_ptr<FllmSettingsContent,decltype(&fllm_settings_content_free)> content(fllm_settings_content_new(rustText(tempFileName)),fllm_settings_content_free);
        if(fllm_settings_content_error(content.get()).len) {
            Q_EMIT errorOccurred(QString::fromUtf8(kli18n("Unable to save settings because the config could not be opened.").untranslatedText()));
            return;
        }
        config=FllmFileText::text(content.get());
    }

    args[QStringLiteral("config")] = config;

    KAuth::Action saveAction(authActionName());
    saveAction.setHelperId(QStringLiteral("org.kde.kcontrol.kcmplasmalogin"));
    saveAction.setArguments(args);

    const auto token=fllm_settings_state_begin(m_state.get());
    if(!token)return;
    auto job = saveAction.execute();
    connect(job,&QObject::destroyed,this,[this,token] {
        if(fllm_settings_state_finish(m_state.get(),token,false))setNeedsSave(true);
    });
    connect(job, &KJob::result, this, [this, job,token] {
        const auto result=fllm_settings_state_finish(m_state.get(),token,job->error()==0);
        if(!result)return;
        QPointer<PlasmaLoginKcm> self(this);
        if (job->error()) {
            Q_EMIT errorOccurred(job->errorString());
        } else {
            settingsChanged();
            if(self)Q_EMIT isDefaultsWallpaperChanged();
        }
        if(self)setNeedsSave(result!=1||!fllm_settings_state_ack_current(m_state.get(),token));
    });
    job->start();
}

QVariantMap PlasmaLoginKcm::syncWallpaper(const QUrl &imageUri)
{
    const auto path=imageUri.toLocalFile();
    std::unique_ptr<FllmSettingsSources,decltype(&fllm_settings_sources_free)> sources(fllm_settings_sources_new(rustText(path)),fllm_settings_sources_free);
    const auto error=qtText(fllm_settings_sources_error(sources.get()));
    if(!error.isEmpty()) { Q_EMIT errorOccurred(error);return {}; }
    QVariantMap result;
    QStringList names;
    for(size_t i=0;i<fllm_settings_sources_count(sources.get());++i) {
        const auto name=qtText(fllm_settings_sources_name(sources.get(),i));
        names.append(name);
        result[QStringLiteral("_fd_")+name]=QVariant::fromValue(QDBusUnixFileDescriptor(fllm_settings_sources_descriptor(sources.get(),i)));
    }
    result.insert(QStringLiteral("wallpapers"),names);
    return result;
}

void PlasmaLoginKcm::synchronizeSettings()
{
    if (KUser("flufflinuxlogin").homeDir().isEmpty()) {
        Q_EMIT errorOccurred(QString::fromUtf8(
            kli18n("Unable to synchronise Plasma settings because the 'flufflinuxlogin' user does not exist. Please check your Fluff Linux Login Manager install.")
                .untranslatedText()));
        return;
    }

    QVariantMap args;

    QString readError;
    auto addConfigFile = [&args,&readError](const QString &path, const QString &key) {
        if (path.isEmpty()) {
            return;
        }

        std::unique_ptr<FllmSettingsContent,decltype(&fllm_settings_content_free)> content(fllm_settings_content_new(rustText(path)),fllm_settings_content_free);
        const auto error=qtText(fllm_settings_content_error(content.get()));
        if(error.isEmpty())args[key]=FllmFileText::text(content.get());
        else if(readError.isEmpty())readError=path+QStringLiteral(": ")+error;
    };

    addConfigFile(QStandardPaths::locate(QStandardPaths::GenericConfigLocation, QStringLiteral("kdeglobals")), QStringLiteral("kdeglobals"));

    addConfigFile(QStandardPaths::locate(QStandardPaths::GenericConfigLocation, QStringLiteral("plasmarc")), QStringLiteral("plasmarc"));

    addConfigFile(QStandardPaths::locate(QStandardPaths::GenericConfigLocation, QStringLiteral("plasma-localerc")), QStringLiteral("plasma-localerc"));

    addConfigFile(QStandardPaths::locate(QStandardPaths::GenericConfigLocation, QStringLiteral("kcminputrc")), QStringLiteral("kcminputrc"));

    addConfigFile(QStandardPaths::locate(QStandardPaths::GenericConfigLocation, QStringLiteral("kwinoutputconfig.json")),
                  QStringLiteral("kwinoutputconfig.json"));

    const QString fontconfigPath = QStandardPaths::locate(QStandardPaths::GenericConfigLocation, QStringLiteral("fontconfig"), QStandardPaths::LocateDirectory);
    if (!fontconfigPath.isEmpty()) {
        addConfigFile(QStandardPaths::locate(QStandardPaths::GenericConfigLocation,QStringLiteral("fontconfig/fonts.conf")), QStringLiteral("fontconfig/fonts.conf"));
    }

    addConfigFile(QStandardPaths::locate(QStandardPaths::GenericConfigLocation, QStringLiteral("kxkbrc")), QStringLiteral("kxkbrc"));

    if(!readError.isEmpty()) { Q_EMIT errorOccurred(readError); return; }

    KAuth::Action syncAction(QStringLiteral("org.kde.kcontrol.kcmplasmalogin.sync"));
    syncAction.setHelperId(QStringLiteral("org.kde.kcontrol.kcmplasmalogin"));
    syncAction.setArguments(args);

    auto job = syncAction.execute();
    connect(job, &KJob::result, this, [this, job] {
        if (job->error()) {
            Q_EMIT errorOccurred(job->errorString());
        }
        Q_EMIT syncAttempted();
    });
    job->start();
}

void PlasmaLoginKcm::resetSynchronizedSettings()
{
    if (KUser("flufflinuxlogin").homeDir().isEmpty()) {
        Q_EMIT errorOccurred(
            QString::fromUtf8(kli18n("Unable to reset Plasma settings because the 'flufflinuxlogin' user does not exist. Please check your Fluff Linux Login Manager install.")
                                  .untranslatedText()));
        return;
    }

    KAuth::Action resetAction(QStringLiteral("org.kde.kcontrol.kcmplasmalogin.reset"));
    resetAction.setHelperId(QStringLiteral("org.kde.kcontrol.kcmplasmalogin"));

    auto job = resetAction.execute();
    connect(job, &KJob::result, this, [this, job] {
        if (job->error()) {
            Q_EMIT errorOccurred(job->errorString());
        }
        Q_EMIT syncAttempted();
    });
    job->start();
}

void PlasmaLoginKcm::defaults()
{
    KQuickManagedConfigModule::defaults();
    m_wallpaperSettings->defaults();

    updateState();
    Q_EMIT defaultsCalled();
}

void PlasmaLoginKcm::updateState()
{
    fllm_settings_state_edit(m_state.get(),false);
    settingsChanged();
    Q_EMIT isDefaultsWallpaperChanged();
}

void PlasmaLoginKcm::forceUpdateState()
{
    fllm_settings_state_edit(m_state.get(),true);
    settingsChanged();
    Q_EMIT isDefaultsWallpaperChanged();
}

void PlasmaLoginKcm::configurationEdited()
{
    fllm_settings_state_edit(m_state.get(),fllm_settings_state_force(m_state.get()));
}

bool PlasmaLoginKcm::isSaveNeeded() const
{
    return fllm_settings_state_force(m_state.get()) || m_wallpaperSettings->isSaveNeeded();
}

bool PlasmaLoginKcm::isDefaults() const
{
    return m_wallpaperSettings->isDefaults();
}

KConfigPropertyMap *PlasmaLoginKcm::wallpaperConfiguration() const
{
    return m_wallpaperSettings->wallpaperConfiguration();
}

PlasmaLoginSettings *PlasmaLoginKcm::settings() const
{
    return &PlasmaLoginSettings::getInstance();
}

QString PlasmaLoginKcm::currentWallpaper() const
{
    return PlasmaLoginSettings::getInstance().wallpaperPluginId();
}

bool PlasmaLoginKcm::isDefaultsWallpaper() const
{
    return m_wallpaperSettings->isDefaults();
}

QUrl PlasmaLoginKcm::wallpaperConfigFile() const
{
    return m_wallpaperSettings->wallpaperConfigFile();
}

WallpaperIntegration *PlasmaLoginKcm::wallpaperIntegration() const
{
    return m_wallpaperSettings->wallpaperIntegration();
}

UserModel *PlasmaLoginKcm::userModel() const
{
    static UserModel userModel;
    return &userModel;
}

SessionModel *PlasmaLoginKcm::sessionModel() const
{
    static SessionModel sessionModel;
    return &sessionModel;
}

QString PlasmaLoginKcm::currentUser() const
{
    return KUser().loginName();
}

bool PlasmaLoginKcm::KDEWalletAvailable()
{
    return !QStandardPaths::findExecutable(QLatin1String("kwalletmanager5")).isEmpty();
}

void PlasmaLoginKcm::openKDEWallet()
{
    KService::Ptr kwalletmanagerService = KService::serviceByDesktopName(QStringLiteral("org.kde.kwalletmanager"));
    auto *job = new KIO::ApplicationLauncherJob(kwalletmanagerService);
    job->start();
}

#include "kcm.moc"

#include "moc_kcm.cpp"
