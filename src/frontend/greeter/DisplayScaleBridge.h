// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>

class KeyboardController;

// Qt glue between the greeter's single QML controller, KScreen and Rust.
class DisplayScaleBridge final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool enabled MEMBER m_enabled CONSTANT)
public:
    DisplayScaleBridge(KeyboardController *keyboard, bool enabled, QObject *parent);
    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void finished();

private:
    KeyboardController *const m_keyboard;
    const bool m_enabled;
};
