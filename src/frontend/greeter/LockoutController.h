// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QElapsedTimer>
#include <QTimer>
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
    QString m_user;
    quint32 m_serial = 0;
    qint64 m_remaining = -2;
    QElapsedTimer m_received;
    QTimer m_poll, m_tick;
};
