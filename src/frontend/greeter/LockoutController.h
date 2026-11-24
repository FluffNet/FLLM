// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QTimer>
#include "core.h"
#include <memory>
namespace PLASMALOGIN { class GreeterProxy; }
class LockoutController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(qint64 remaining READ remaining NOTIFY changed)
public:
    explicit LockoutController(PLASMALOGIN::GreeterProxy *proxy, QObject *parent = nullptr);
    Q_INVOKABLE void selectUser(const QString &username);
    qint64 remaining() const;
signals:
    void changed();
private:
    void refresh();
    PLASMALOGIN::GreeterProxy *m_proxy;
    std::unique_ptr<FllmLockoutState, decltype(&fllm_lockout_state_free)> m_state{fllm_lockout_state_new(), fllm_lockout_state_free};
    QTimer m_poll, m_tick;
};
