// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <KUser>
#include <QDBusConnection>
#include <QFutureWatcher>
#include <QObject>
#include <QString>
#include <QtConcurrentRun>
#include <QtQml/qqmlregistration.h>
#include <outputorderwatcher.h>

#include "models/usermodel.h"
#include "../../daemon/UserLockout.h"

extern "C" bool fllm_locker_remote(const char *login);

class LockSession : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int loginUserCount MEMBER m_loginUserCount CONSTANT)
    Q_PROPERTY(QStringList outputOrder READ outputOrder NOTIFY outputOrderChanged)

    // Keep only the greeter's count for this locker, without retaining profiles.
    const int m_loginUserCount = UserModel().rowCount();
    QFutureWatcher<qint64> m_lockout;
    OutputOrderWatcher m_outputs{this};

public:
    LockSession()
    {
        // Destination for the keyboard's private, payload-free activity signal.
        QDBusConnection::sessionBus().registerService(QStringLiteral("org.flufflinux.LockScreen"));
        connect(&m_outputs, &OutputOrderWatcher::outputOrderChanged, this, &LockSession::outputOrderChanged);
        connect(&m_lockout, &QFutureWatcher<qint64>::finished, this, [this] {
            Q_EMIT lockoutReceived(m_lockout.result());
        });
    }

    QStringList outputOrder() const { return m_outputs.outputOrder(); }

    // Bridge only the locker process's own account. Keep NSS and file reads
    // off the input thread, with at most one lookup in flight.
    Q_INVOKABLE void requestLockout()
    {
        if (m_lockout.isRunning()) return;
        m_lockout.setFuture(QtConcurrent::run([] {
            return FllmLockout::readUser(KUser().loginName(), QStringLiteral("/etc/pam.d"),
                                        QStringLiteral("/usr/lib/pam.d"), QStringLiteral("kde"));
        }));
    }

    Q_INVOKABLE bool remoteConnected(const QString &login) const
    {
        return fllm_locker_remote(login.toUtf8().constData());
    }

Q_SIGNALS:
    void outputOrderChanged();
    void lockoutReceived(qint64 seconds);
};
