// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QDBusConnection>
#include "DisplayManager.h"
#include "DaemonApp.h"
#include "SeatManager.h"
using namespace PLASMALOGIN;
namespace PLASMALOGIN {
DaemonApp *DaemonApp::self=nullptr;
DisplayManager *DaemonApp::displayManager() const{qFatal("fixture has no application manager");}
SeatManager *DaemonApp::seatManager() const{qFatal("fixture cannot switch seats");}
void SeatManager::switchToGreeter(const QString &){qFatal("fixture cannot switch seats");}
}
class InventoryTest:public QObject {
    Q_OBJECT
private slots:
    void initTestCase(){
        const auto address=qgetenv("DBUS_SESSION_BUS_ADDRESS");
        QVERIFY(!address.isEmpty());qputenv("DBUS_SYSTEM_BUS_ADDRESS",address);
        QVERIFY(QDBusConnection::systemBus().isConnected());
    }
    void duplicatesAndFiltering(){
        DisplayManager manager;
        QSignalSpy added(&manager,&DisplayManager::SeatAdded);
        manager.AddSeat("seat0");manager.AddSeat("seat0");manager.AddSeat("seat1");
        QCOMPARE(added.count(),2);QCOMPARE(manager.Seats().size(),2);
        manager.AddSession("Session1","seat0",QString::fromUtf8("אב"));
        manager.AddSession("Session1","seat1","replacement");
        manager.AddSession("Session2","seat1","other");
        QCOMPARE(manager.Sessions().size(),2);
        auto seat=qobject_cast<DisplayManagerSeat *>(QDBusConnection::systemBus().objectRegisteredAt(manager.seatPath("seat0")));
        QVERIFY(seat);QCOMPARE(manager.Sessions(seat).size(),1);
        auto session=qobject_cast<DisplayManagerSession *>(QDBusConnection::systemBus().objectRegisteredAt(manager.sessionPath("Session1")));
        QVERIFY(session);QCOMPARE(session->User(),QString::fromUtf8("אב"));
    }
    void deferredOriginalRemovalCannotUnregisterReplacement(){
        DisplayManager manager;
        manager.AddSeat("seat0");manager.AddSeat("seat1");
        const auto path=manager.seatPath("seat0");
        QPointer<QObject> old=QDBusConnection::systemBus().objectRegisteredAt(path);
        connect(&manager,&DisplayManager::SeatRemoved,this,[&](const auto &){manager.AddSeat("seat0");});
        manager.RemoveSeat("seat0");
        QPointer<QObject> replacement=QDBusConnection::systemBus().objectRegisteredAt(path);
        QVERIFY(old);QVERIFY(replacement);QVERIFY(old!=replacement);
        QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        QVERIFY(!old);QVERIFY(replacement);
        QCOMPARE(QDBusConnection::systemBus().objectRegisteredAt(path),replacement.data());
        QCOMPARE(manager.Seats().size(),2);
        manager.RemoveSeat("absent");QCOMPARE(manager.Seats().size(),2);
    }
    void removalObserverCanDestroyInventory(){
        QPointer<DisplayManager> manager=new DisplayManager;
        manager->AddSession("Session3","seat0","original");
        connect(manager,&DisplayManager::SessionRemoved,this,[&](const auto &){delete manager.data();});
        manager->RemoveSession("Session3");QVERIFY(!manager);
        QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    }
};
QTEST_GUILESS_MAIN(InventoryTest)
#include "probe.moc"
