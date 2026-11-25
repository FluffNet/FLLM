// SPDX-FileCopyrightText: 2013 Abdurrahman AVCI <abdurrahmanavci@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include "LogindSeat.h"
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QPointer>
namespace PLASMALOGIN {
LogindSeat::LogindSeat(FllmSeats *state,uint64_t token,const QString &name,const QString &path,const QDBusConnection &bus,const QString &service,const QString &interface,QObject *parent)
    :QObject(parent),m_state(state),m_token(token),m_name(name),m_path(path),m_bus(bus),m_service(service),m_interface(interface)
{
    if (m_bus.connect(service,path,QStringLiteral("org.freedesktop.DBus.Properties"),QStringLiteral("PropertiesChanged"),this,SLOT(propertiesChanged(QString,QVariantMap,QStringList)))) read();
}
void LogindSeat::read()
{
    sendRead(fllm_seats_request(m_state,rustText(m_name),m_token));
}
void LogindSeat::sendRead(uint64_t revision)
{
    if(!fllm_seats_pending(m_state,rustText(m_name),m_token,revision))return;
    auto message=QDBusMessage::createMethodCall(m_service,m_path,QStringLiteral("org.freedesktop.DBus.Properties"),QStringLiteral("Get"));
    message<<m_interface<<QStringLiteral("CanGraphical");
    auto watcher=new QDBusPendingCallWatcher(m_bus.asyncCall(message),this);
    connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,watcher,revision]{
        const QDBusPendingReply<QDBusVariant> reply=*watcher;
        watcher->deleteLater();
        const auto next=fllm_seats_complete(m_state,rustText(m_name),m_token,revision);
        QPointer<LogindSeat> original(this);
        if(!reply.isError())apply(revision,reply.value().variant());
        if(original&&next)sendRead(next);
    });
}
void LogindSeat::apply(uint64_t revision,const QVariant &value)
{
    if(value.metaType().id()!=QMetaType::Bool)return;
    const auto change=fllm_seats_update(m_state,rustText(m_name),m_token,revision,value.toBool());
    if(change>0)Q_EMIT canGraphicalChanged(change==2);
}
void LogindSeat::propertiesChanged(const QString &interface,const QVariantMap &changed,const QStringList &invalidated)
{
    if(interface!=m_interface)return;
    const auto name=QStringLiteral("CanGraphical");
    if(changed.contains(name)) {
        if(changed.value(name).metaType().id()==QMetaType::Bool) {
            const auto change=fllm_seats_observed(m_state,rustText(m_name),m_token,changed.value(name).toBool());
            if(change>0)Q_EMIT canGraphicalChanged(change==2);
        } else read();
    } else if(invalidated.contains(name))read();
}
}
#include "moc_LogindSeat.cpp"
