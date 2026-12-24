// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QString>
namespace FllmLockout {
// -2: unavailable/unsupported, -1: administrator reset, 0: unlocked.
qint64 remaining(const QByteArray &records, quint64 now, quint32 deny, quint32 interval, quint32 unlock);
qint64 readUser(const QString &username, const QString &pamDirectory = QStringLiteral("/etc/pam.d"),
                const QString &vendorPamDirectory = QStringLiteral("/usr/lib/pam.d"),
                const QString &service = QStringLiteral("plasmalogin"));
}
