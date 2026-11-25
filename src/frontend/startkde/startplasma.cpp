// SPDX-FileCopyrightText: 2019 Aleix Pol Gonzalez <aleixpol@kde.org>
// SPDX-FileCopyrightText: 2014-2015 Martin Klapetek <mklapetek@kde.org>
// SPDX-FileCopyrightText: 2018 Kai Uwe Broulik <kde@privat.broulik.de>
// SPDX-FileCopyrightText: 2023 Ismael Asensio <isma.af@gmail.com>
// SPDX-FileCopyrightText: 2024 Harald Sitter <sitter@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: LGPL-2.0-or-later
// KDE/Qt configuration, package and D-Bus adapter. Startup ordering, environment
// policy and original unit-job cleanup live in Rust.
#include "SessionEnvironment.h"
#include "lookandfeelsettings.h"
#include "klookandfeelmanager.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDebug>
#include <QEventLoop>
#include <QFile>
#include <QStandardPaths>
#include <KConfig>
#include <KConfigGroup>
#include <KPackage/Package>
#include <KPackage/PackageLoader>
#include <KSignalHandler>
#include <KUpdateLaunchEnvironmentJob>
#include <signal.h>
extern "C" int32_t fllm_greeter_startup_run(void *,int32_t (*)(void *,uint32_t));
using PLASMALOGIN::SessionEnvironment;
class Startup {
public:
    SessionEnvironment environment{QProcessEnvironment::systemEnvironment()};
    const QString configDir=QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    bool cancelled=false;
    QProcessEnvironment applied=QProcessEnvironment::systemEnvironment();
    void applyEnvironment() {
        const auto values=environment.toQt();
        for(const auto &key:values.keys()) {
            if(!applied.contains(key)||applied.value(key)!=values.value(key))qputenv(key.toLocal8Bit().constData(),values.value(key).toLocal8Bit());
        }
        applied=values;
    }
    void keyboard() {
        const QString service=QStringLiteral("org.freedesktop.locale1");
        auto request=QDBusMessage::createMethodCall(service,QStringLiteral("/org/freedesktop/locale1"),QStringLiteral("org.freedesktop.DBus.Properties"),QStringLiteral("GetAll"));
        request<<service;
        const auto reply=QDBusConnection::systemBus().call(request);
        if(reply.type()!=QDBusMessage::ReplyMessage||reply.arguments().size()!=1||reply.arguments()[0].metaType()!=QMetaType::fromType<QDBusArgument>()) {
            qWarning()<<"Could not read locale1 keyboard properties"<<reply;return;
        }
        const auto properties=qdbus_cast<QVariantMap>(reply.arguments()[0]);
        const auto model=properties.value(QStringLiteral("X11Model")).toString(),layout=properties.value(QStringLiteral("X11Layout")).toString(),variant=properties.value(QStringLiteral("X11Variant")).toString(),options=properties.value(QStringLiteral("X11Options")).toString();
        fllm_startup_keyboard(environment.state(),rustText(model),rustText(layout),rustText(variant),rustText(options));
        applyEnvironment();
    }
    void appearance() {
        const auto extra=configDir+QStringLiteral("/kdedefaults");
        if(!fllm_startup_directory(rustText(extra)))qWarning()<<"Could not create KDE defaults directory"<<extra;
        fllm_startup_config_dirs(environment.state(),rustText(extra));applyEnvironment();
        const LookAndFeelSettings settings;
        const auto selected=settings.lookAndFeelPackage();
        QFile active(extra+QStringLiteral("/package"));
        const auto line=active.open(QIODevice::ReadOnly)?QString::fromUtf8(active.readLine()):QString();
        if(fllm_startup_theme_changed(rustText(line),rustText(selected))) {
            auto package=KPackage::PackageLoader::self()->loadPackage(QStringLiteral("Plasma/LookAndFeel"),selected);
            KLookAndFeelManager manager;manager.setMode(KLookAndFeelManager::Mode::Defaults);manager.save(package,KLookAndFeelManager::AllSettings);
        }
        KLookAndFeelManager manager;manager.setMode(KLookAndFeelManager::Mode::Apply);
        KConfig globals(QStringLiteral("kdeglobals"));auto group=globals.group(QStringLiteral("General"));
        const auto scheme=group.readEntry("ColorScheme",QStringLiteral("BreezeLight"));
        const auto path=manager.colorSchemeFile(scheme);
        QFile file(path);QCryptographicHash hash(QCryptographicHash::Sha1);
        if(!path.isEmpty()&&file.open(QIODevice::ReadOnly)&&hash.addData(&file)) {
            const auto current=QString::fromUtf8(hash.result().toHex()),previous=group.readEntry("ColorSchemeHash",QString());
            if(fllm_startup_theme_changed(rustText(current),rustText(previous))) {
                manager.setColors(scheme,path);group.writeEntry("ColorSchemeHash",current);group.sync();
            }
        }
    }
    void locale() {
        applied=QProcessEnvironment::systemEnvironment();environment.merge(applied);
        KConfig config(QStringLiteral("plasma-localerc"));
        auto formats=config.group(QStringLiteral("Formats"));
        const auto translations=config.group(QStringLiteral("Translations"));
        for(size_t index=0;;++index) {
            const auto name=qtText(fllm_startup_locale_name(environment.state(),index));if(name.isEmpty())break;
            const auto value=(name==QStringLiteral("LANGUAGE")?translations:formats).readEntry(name,QString());
            fllm_startup_locale_value(environment.state(),index,rustText(value));
        }
        applyEnvironment();
        const auto saved=qtText(fllm_startup_save_lang(environment.state(),formats.hasKey("LANG")));
        if(!saved.isEmpty()){formats.writeEntry("LANG",saved.toUtf8());formats.sync();}
    }
    void synchronize() {
        environment.merge(QProcessEnvironment::systemEnvironment());
        // Preserve the stock KDE API for activation environment updates. Its
        // finished signal has no success/error argument, so no stronger claim is made.
        auto request=QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"),QStringLiteral("/org/freedesktop/systemd1"),QStringLiteral("org.freedesktop.DBus.Properties"),QStringLiteral("Get"));
        request<<QStringLiteral("org.freedesktop.systemd1.Manager")<<QStringLiteral("Environment");
        const auto reply=QDBusConnection::sessionBus().call(request);
        if(reply.type()==QDBusMessage::ReplyMessage&&reply.arguments().size()==1&&reply.arguments()[0].metaType()==QMetaType::fromType<QDBusVariant>()) {
            const auto value=qvariant_cast<QDBusVariant>(reply.arguments()[0]).variant();
            if(value.metaType()==QMetaType::fromType<QStringList>()) {
                const auto assignments=value.toStringList();QList<FllmText> views;
                for(const auto &assignment:assignments)views.append(rustText(assignment));
                SessionEnvironment existing(QProcessEnvironment{});
                fllm_startup_assignments(existing.state(),views.constData(),size_t(views.size()));
                QStringList drop;
                for(const auto &key:existing.toQt().keys())if(fllm_startup_drop(environment.state(),rustText(key)))drop.append(key);
                auto unset=QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"),QStringLiteral("/org/freedesktop/systemd1"),QStringLiteral("org.freedesktop.systemd1.Manager"),QStringLiteral("UnsetEnvironment"));
                unset<<drop;QDBusConnection::sessionBus().call(unset);
            }
        }
        SessionEnvironment activation(environment.toQt());fllm_startup_filter(activation.state());
        QEventLoop loop;auto job=new KUpdateLaunchEnvironmentJob(activation.toQt());
        QObject::connect(job,&KUpdateLaunchEnvironmentJob::finished,&loop,&QEventLoop::quit);loop.exec();
    }
    static int32_t phase(void *opaque,uint32_t operation) {
        auto &self=*static_cast<Startup *>(opaque);
        switch(operation) {
        case 0:
            if(!fllm_startup_directory(rustText(self.configDir)))qWarning()<<"Could not create XDG_CONFIG_HOME"<<self.configDir;
            fllm_startup_defaults(self.environment.state());self.applyEnvironment();return 0;
        case 1:self.keyboard();return 0;
        case 2:self.appearance();return 0;
        case 3:self.locale();return 0;
        case 4:self.synchronize();return 0;
        case 5:return QCoreApplication::exec();
        case 6:return self.cancelled?1:0;
        default:return 1;
        }
    }
};
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);Startup startup;
    auto handler=KSignalHandler::self();handler->watchSignal(SIGTERM);
    QObject::connect(handler,&KSignalHandler::signalReceived,&app,[&](int signal){if(signal==SIGTERM){startup.cancelled=true;app.quit();}});
    return fllm_greeter_startup_run(&startup,Startup::phase);
}
