// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include "Messages.h"
#include "Session.h"

class QLocalSocket;
class QSocketNotifier;

namespace PLASMALOGIN
{
class Auth;
class Session;

class Fingerprint : public QObject
{
    Q_OBJECT
public:
    Fingerprint(const QString &seat, uint vt, QObject *parent);
    ~Fingerprint() override;
    void stop();
    void select(QLocalSocket *socket, quint32 serial, const QString &user);
    void commit(QLocalSocket *socket, quint32 serial, const Session &session);

Q_SIGNALS:
    void authenticated(Auth *worker, QLocalSocket *socket, const QString &user, const Session &session);

private Q_SLOTS:
    void scheduleDiscovery();

private:
    bool availableOnSeat() const;
    void checkSeat();
    void probe();
    void startWorker();
    void cancelWorker();
    void setStatus(FingerprintStatus status);

    const QByteArray m_seat;
    const uint m_vt;
    QPointer<QLocalSocket> m_socket;
    QMetaObject::Connection m_disconnected;
    QTimer m_seatTimer;
    QTimer m_commitTimer;
    QTimer m_discoveryTimer;
    void *m_deviceMonitor = nullptr;
    QSocketNotifier *m_deviceNotifier = nullptr;
    Auth *m_worker = nullptr;
    QString m_user;
    Session m_confirmedSession;
    quint32 m_serial = 0;
    quint64 m_probe = 0;
    quint8 m_recoveryAttempts = 0;
    FingerprintStatus m_status = FingerprintStatus::Hidden;
    bool m_seatAvailable = false;
    bool m_enrolled = false;
    bool m_cancelled = false;
    bool m_discoveryPending = false;
};
}
