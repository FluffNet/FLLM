// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QDBusConnection>
#include <QVariantMap>
#include "core.h"
namespace PLASMALOGIN {
class LogindSeat : public QObject {
    Q_OBJECT
public:
    LogindSeat(FllmSeats *,uint64_t,const QString &,const QString &,const QDBusConnection &,const QString &,const QString &,QObject *parent);
    QString name() const {return m_name;}
Q_SIGNALS:
    void canGraphicalChanged(bool);
private Q_SLOTS:
    void propertiesChanged(const QString &,const QVariantMap &,const QStringList &);
private:
    void read();
    void sendRead(uint64_t);
    void apply(uint64_t,const QVariant &);
    FllmSeats *const m_state;
    const uint64_t m_token;
    const QString m_name,m_path;
    QDBusConnection m_bus;
    const QString m_service,m_interface;
};
}
