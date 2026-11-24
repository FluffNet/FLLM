// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include "LockoutController.h"
#include "core.h"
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
        if (!fllm_lockout_receive(m_state.get(), serial, seconds)) return;
        m_tick.start();
        emit changed();
    });
    connect(proxy, &PLASMALOGIN::GreeterProxy::keyboardConfigReceived, this, &LockoutController::refresh);
    connect(proxy, &PLASMALOGIN::GreeterProxy::loginFailed, this, &LockoutController::refresh);
    connect(proxy, &PLASMALOGIN::GreeterProxy::daemonConnected, this, &LockoutController::refresh);
    connect(proxy, &PLASMALOGIN::GreeterProxy::socketDisconnected, this, [this] {
        fllm_lockout_disconnect(m_state.get());
        m_tick.stop();
        emit changed();
    });
}
void LockoutController::selectUser(const QString &username)
{
    const bool selected = fllm_lockout_select(m_state.get(), rustText(username));
    m_tick.stop();
    m_poll.stop();
    emit changed();
    if (selected && m_proxy) { refresh(); m_poll.start(); }
}
void LockoutController::refresh()
{
    uint32_t serial = 0;
    if (fllm_lockout_request(m_state.get(), m_proxy && m_proxy->isConnected(), &serial))
        m_proxy->requestLockout(serial, qtText(fllm_lockout_user(m_state.get())));
}
qint64 LockoutController::remaining() const
{
    return fllm_lockout_remaining(m_state.get());
}
