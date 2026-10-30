// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include "../../src/daemon/UserLockout.h"
#include <cstring>
static QByteArray record(quint64 time, quint16 status = 1)
{
    QByteArray data(64, '\0');
    std::memcpy(data.data() + 54, &status, sizeof(status));
    std::memcpy(data.data() + 56, &time, sizeof(time));
    return data;
}
class LockoutTest : public QObject {
    Q_OBJECT
private slots:
    void countdown() {
        const auto data = record(990) + record(995) + record(1000);
        QCOMPARE(FllmLockout::remaining(data, 1001, 3, 900, 180), 180);
        QCOMPARE(FllmLockout::remaining(data, 1180, 3, 900, 180), 1);
        QCOMPARE(FllmLockout::remaining(data, 1181, 3, 900, 180), 0);
        QCOMPARE(FllmLockout::remaining(data, 1001, 3, 900, 600), 600);
        QCOMPARE(FllmLockout::remaining(data, 1001, 3, 900, 0), -1);
        QCOMPARE(FllmLockout::remaining(data, 1001, 0, 900, 180), 0);
        QCOMPARE(FllmLockout::remaining(data, 1001, 4, 900, 180), 0);
    }
    void records() {
        QCOMPARE(FllmLockout::remaining({}, 1000, 3, 900, 180), 0);
        QCOMPARE(FllmLockout::remaining("malformed", 1000, 3, 900, 180), -2);
        QCOMPARE(FllmLockout::remaining(record(1001), 1000, 1, 900, 180), -2);
        QCOMPARE(FllmLockout::remaining(record(1000, 0), 1001, 1, 900, 180), 0);
        QCOMPARE(FllmLockout::remaining(record(100) + record(999) + record(1000), 1001, 3, 900, 180), 0);
        QCOMPARE(FllmLockout::readUser("../root"), -2);
    }
};
QTEST_GUILESS_MAIN(LockoutTest)
#include "lockouttest.moc"
