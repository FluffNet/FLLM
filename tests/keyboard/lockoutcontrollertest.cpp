// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>
#include "../../src/frontend/greeter/LockoutController.h"
#include "../../src/frontend/greeter/backend/GreeterProxy.h"
#include "SocketWriter.h"
class LockoutControllerTest : public QObject {
    Q_OBJECT
private slots:
    void switchingAndWireFormat() {
        QTemporaryDir dir;
        QLocalServer server;
        QVERIFY(server.listen(dir.path() + "/socket"));
        qputenv("SDDM_SOCKET", QFile::encodeName(server.fullServerName()));
        PLASMALOGIN::GreeterProxy proxy;
        LockoutController controller(&proxy);
        QTRY_VERIFY(server.hasPendingConnections());
        auto *socket = server.nextPendingConnection();
        QTRY_VERIFY(proxy.isConnected());
        QTRY_VERIFY(socket->bytesAvailable() >= 4);
        socket->readAll();
        controller.selectUser("alice");
        QTest::qWait(50);
        QCOMPARE(socket->bytesAvailable(), 0); // Older daemons receive no unknown request.
        { PLASMALOGIN::SocketWriter(socket) << quint32(PLASMALOGIN::DaemonMessages::KeyboardConfig) << quint32(1) << QStringLiteral("{\"LockoutSupported\":true}"); }

        QTRY_VERIFY(socket->bytesAvailable() >= 22);
        QDataStream input(socket);
        quint32 type, alice, bob, retry; QString name;
        input >> type >> alice >> name;
        QCOMPARE(type, quint32(PLASMALOGIN::GreeterMessages::Lockout));
        QCOMPARE(name, "alice");
        controller.selectUser("bob");
        QTRY_VERIFY(socket->bytesAvailable() >= 18);
        input >> type >> bob >> name;
        QCOMPARE(name, "bob");
        {
            PLASMALOGIN::SocketWriter(socket) << quint32(PLASMALOGIN::DaemonMessages::Lockout) << bob << qint64(-1);
            PLASMALOGIN::SocketWriter(socket) << quint32(PLASMALOGIN::DaemonMessages::Lockout) << alice << qint64(180);
        }
        QTRY_COMPARE(controller.remaining(), -1);
        controller.selectUser("alice");
        QCOMPARE(controller.remaining(), -2);
        QTRY_VERIFY(socket->bytesAvailable() >= 22);
        input >> type >> retry >> name;
        { PLASMALOGIN::SocketWriter(socket) << quint32(PLASMALOGIN::DaemonMessages::Lockout) << retry << qint64(180); }
        QTRY_COMPARE(controller.remaining(), 180);
        QTRY_COMPARE_WITH_TIMEOUT(controller.remaining(), 179, 2000);
        { PLASMALOGIN::SocketWriter(socket) << quint32(PLASMALOGIN::DaemonMessages::Lockout) << retry << qint64(0); }
        QTRY_COMPARE(controller.remaining(), 0);
        controller.selectUser("");
        QCOMPARE(controller.remaining(), -2);
        { PLASMALOGIN::SocketWriter(socket) << quint32(PLASMALOGIN::DaemonMessages::Lockout) << retry << qint64(180); }
        QTest::qWait(50);
        QCOMPARE(controller.remaining(), -2);
    }
};
QTEST_GUILESS_MAIN(LockoutControllerTest)
#include "lockoutcontrollertest.moc"
