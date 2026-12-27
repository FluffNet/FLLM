// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QtQml/qqmlregistration.h>

extern "C" bool fllm_directory_logins();
extern "C" int fllm_desktop_status();

class SessionInfo : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool directoryLogins READ directoryLogins CONSTANT)

public:
    bool directoryLogins() const { return fllm_directory_logins(); }
    Q_INVOKABLE int desktopStatus() const { return fllm_desktop_status(); }
};
