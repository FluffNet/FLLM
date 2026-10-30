// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include "LockoutController.h"
#include "backend/GreeterProxy.h"
LockoutController::LockoutController(PLASMALOGIN::GreeterProxy *proxy, QObject *parent)
    : QObject(parent), m_proxy(proxy)
{
    m_poll.setInterval(5000);
    m_tick.setInterval(1000);
    connect(&m_poll, &QTimer::timeout, this, &LockoutController::refresh);
    connect(&m_tick, &QTimer::timeout, this, &LockoutController::changed);
    if (!proxy) return;
    connect(proxy, &PLASMALOGIN::GreeterProxy::lockoutReceived, this, [this](quint32 serial, qint64 seconds) {
        if (serial != m_serial) return;
        m_remaining = seconds;
        m_received.restart();
        m_tick.start();
        emit changed();
    });
    connect(proxy, &PLASMALOGIN::GreeterProxy::keyboardConfigReceived, this, &LockoutController::refresh);
    connect(proxy, &PLASMALOGIN::GreeterProxy::loginFailed, this, &LockoutController::refresh);
    connect(proxy, &PLASMALOGIN::GreeterProxy::daemonConnected, this, &LockoutController::refresh);
    connect(proxy, &PLASMALOGIN::GreeterProxy::socketDisconnected, this, [this] {
        ++m_serial;
        m_remaining = -2;
        m_tick.stop();
        emit changed();
    });
}
void LockoutController::selectUser(const QString &username)
{
    ++m_serial;
    m_user = username;
    m_remaining = -2;
    m_tick.stop();
    m_poll.stop();
    emit changed();
    if (!username.isEmpty() && m_proxy) { refresh(); m_poll.start(); }
}
void LockoutController::refresh()
{
    if (m_proxy && m_proxy->isConnected() && !m_user.isEmpty()) m_proxy->requestLockout(++m_serial, m_user);
}
qint64 LockoutController::remaining() const
{
    // Expire stale snapshots if the backend stops responding.
    if (!m_received.isValid() || m_received.elapsed() > 15000) return -2;
    return m_remaining > 0 ? qMax(qint64(0), m_remaining - m_received.elapsed() / 1000) : m_remaining;
}
