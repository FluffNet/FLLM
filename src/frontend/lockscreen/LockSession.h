// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

extern "C" bool fllm_locker_remote(const char *login);

class LockSession : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    Q_INVOKABLE bool remoteConnected(const QString &login) const
    {
        return fllm_locker_remote(login.toUtf8().constData());
    }
};
