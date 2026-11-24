// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDBusConnection>
#include <QString>
namespace PLASMALOGIN {
struct ReuseInventory {
    QString id;
    QString pin;
    QString error;
};
// Qt D-Bus transport adapter. Retry and identity continuity policy live in Rust.
ReuseInventory readReuseInventory(const QDBusConnection &bus, const QString &service,
    const QString &user, uint uid, const QString &seat, const QString &type,
    const QString &originalPin = {});
}
