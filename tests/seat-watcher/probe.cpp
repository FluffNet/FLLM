// SPDX-License-Identifier: GPL-2.0-or-later
// Actual Qt D-Bus watcher with a private fake logind object. No PAM, VT, desktop
// creation, system-bus ownership, activation or installed service is involved.
#include "LogindSeat.h"
#include <QDBusVirtualObject>
#include <QDBusVariant>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QPointer>
#include <QTimer>
#include <QTest>
#include <QSignalSpy>
#include <memory>
using PLASMALOGIN::LogindSeat;
namespace {
const QString service=QStringLiteral("org.flufflinux.TestSeat");
const QString interface=QStringLiteral("org.freedesktop.login1.Seat");
const QString path=QStringLiteral("/org/flufflinux/seat0");
const QString name=QStringLiteral("seat0");
class Object:public QDBusVirtualObject {
public:
    int delay=0,requests=0,replies=0;
    bool hold=false;
    QList<QDBusMessage> pending;
    QVariant value=false;
    QString introspect(const QString &)const override{return {};}
    bool handleMessage(const QDBusMessage &m,const QDBusConnection &bus)override {
        if(m.interface()!=QStringLiteral("org.freedesktop.DBus.Properties")||m.member()!=QStringLiteral("Get"))return false;
        m.setDelayedReply(true);
        ++requests;
        if(hold) { pending.append(m); return true; }
        const auto captured=value;
        QTimer::singleShot(delay,this,[this,m,bus,captured]{bus.send(m.createReply(QVariant::fromValue(QDBusVariant(captured))));++replies;});
        return true;
    }
    void release(QVariant value) {
        const auto held=std::exchange(pending,{});
        for(const auto &m:held) { QVERIFY(QDBusConnection::sessionBus().send(m.createReply(QVariant::fromValue(QDBusVariant(value))))); ++replies; }
    }
    void notify(QVariantMap values,QStringList invalidated={}) {
        auto m=QDBusMessage::createSignal(path,QStringLiteral("org.freedesktop.DBus.Properties"),QStringLiteral("PropertiesChanged"));
        m<<interface<<values<<invalidated;
        QVERIFY(QDBusConnection::sessionBus().send(m));
    }
};
}
class Probe:public QObject {
    Q_OBJECT
private Q_SLOTS:
    void invalidationBurstKeepsOneOriginalReadAndOneRefresh() {
        QDBusConnection::disconnectFromBus("seat-observer");
        auto client=QDBusConnection::connectToBus(QDBusConnection::SessionBus,"seat-observer");QVERIFY(client.isConnected());
        auto bus=QDBusConnection::sessionBus();QVERIFY(bus.registerService(service));
        Object object;object.hold=true;QVERIFY(bus.registerVirtualObject(path,&object));
        std::unique_ptr<FllmSeats,decltype(&fllm_seats_free)> state(fllm_seats_new(),fllm_seats_free);
        const auto token=fllm_seats_add(state.get(),rustText(name),rustText(path),false);
        QObject owner;
        auto node=new LogindSeat(state.get(),token,name,path,client,service,interface,&owner);
        QSignalSpy changes(node,&LogindSeat::canGraphicalChanged);
        QTRY_COMPARE(object.requests,1);
        for(int i=0;i<1000;++i)object.notify({}, {"CanGraphical"});
        // This known-value notification is delivered after the whole burst on
        // the same bus connection, giving the assertion an ordering boundary.
        object.notify({{"CanGraphical",true}});
        QTRY_COMPARE(changes.count(),1);
        QCOMPARE(node->findChildren<QDBusPendingCallWatcher *>().size(),1);
        QCOMPARE(object.requests,1);
        object.release(false);QTest::qWait(30);QCOMPARE(changes.count(),1);
        QCOMPARE(object.requests,1); // newer complete value supersedes refresh
        object.notify({}, {"CanGraphical"});QTRY_COMPARE(object.requests,2);
        for(int i=0;i<1000;++i)object.notify({}, {"CanGraphical"});
        QTest::qWait(100);
        QCOMPARE(node->findChildren<QDBusPendingCallWatcher *>().size(),1);
        QCOMPARE(object.requests,2);
        object.release(false);QTRY_COMPARE(object.requests,3);QCOMPARE(changes.count(),1);
        object.release(false);QTRY_COMPARE(changes.count(),2);
        QCOMPARE(changes.at(1).at(0).toBool(),false);
        QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        QCOMPARE(node->findChildren<QDBusPendingCallWatcher *>().size(),0);
        bus.unregisterObject(path);QVERIFY(bus.unregisterService(service));
    }
    void queuedInitialReplyDuplicateSignalsAndInvalidation() {
        QDBusConnection::disconnectFromBus("seat-observer");
        auto client=QDBusConnection::connectToBus(QDBusConnection::SessionBus,"seat-observer");QVERIFY(client.isConnected());
        auto bus=QDBusConnection::sessionBus();QVERIFY(bus.isConnected());QVERIFY(bus.registerService(service));
        Object object;QVERIFY(bus.registerVirtualObject(path,&object));
        std::unique_ptr<FllmSeats,decltype(&fllm_seats_free)> state(fllm_seats_new(),fllm_seats_free);
        const auto token=fllm_seats_add(state.get(),rustText(name),rustText(path),false);
        QObject owner;
        object.delay=100;
        auto node=new LogindSeat(state.get(),token,name,path,client,service,interface,&owner);
        QSignalSpy changes(node,&LogindSeat::canGraphicalChanged);
        QTRY_COMPARE(object.requests,1);
        object.notify({{"CanGraphical",true}});
        QTRY_COMPARE(changes.count(),1);QCOMPARE(changes.at(0).at(0).toBool(),true);
        QTRY_COMPARE(object.replies,1); // original false reply arrives after true
        QCOMPARE(changes.count(),1);
        object.notify({{"CanGraphical",true}});
        QTest::qWait(30);QCOMPARE(changes.count(),1);
        object.delay=0;object.value=false;
        object.notify({}, {"CanGraphical"});
        QTRY_COMPARE(object.requests,2);QTRY_COMPARE(changes.count(),2);
        QCOMPARE(changes.at(1).at(0).toBool(),false);
        object.value=QString("not bool");object.notify({}, {"CanGraphical"});
        QTRY_COMPARE(object.replies,3);QCOMPARE(changes.count(),2);
        bus.unregisterObject(path);QVERIFY(bus.unregisterService(service));
    }
    void destroyedOriginalWatcherAndOldGenerationCannotRevive() {
        QDBusConnection::disconnectFromBus("seat-observer");
        auto client=QDBusConnection::connectToBus(QDBusConnection::SessionBus,"seat-observer");QVERIFY(client.isConnected());
        auto bus=QDBusConnection::sessionBus();QVERIFY(bus.registerService(service));
        Object object;object.delay=120;object.value=true;QVERIFY(bus.registerVirtualObject(path,&object));
        std::unique_ptr<FllmSeats,decltype(&fllm_seats_free)> state(fllm_seats_new(),fllm_seats_free);
        const auto token=fllm_seats_add(state.get(),rustText(name),rustText(path),false);
        auto owner=std::make_unique<QObject>();
        auto node=new LogindSeat(state.get(),token,name,path,client,service,interface,owner.get());
        QSignalSpy changes(node,&LogindSeat::canGraphicalChanged);
        QTRY_COMPARE(object.requests,1);
        auto watchers=node->findChildren<QDBusPendingCallWatcher *>();QCOMPARE(watchers.size(),1);
        QPointer<QDBusPendingCallWatcher> retained=watchers.first();
        const QString replacement="/replacement";
        const auto newer=fllm_seats_add(state.get(),rustText(name),rustText(replacement),false);QVERIFY(newer!=token);
        QTRY_COMPARE(object.replies,1);QCOMPARE(changes.count(),0);
        object.notify({{"CanGraphical",true}});QTest::qWait(30);QCOMPARE(changes.count(),0);
        QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);QVERIFY(retained.isNull());
        // A still-pending watcher is owned by its original node, so destruction
        // cannot leak it while waiting for a service reply.
        const auto current=fllm_seats_add(state.get(),rustText(name),rustText(path),false);
        auto second=new LogindSeat(state.get(),current,name,path,client,service,interface,owner.get());
        QTRY_COMPARE(object.requests,2);
        watchers=second->findChildren<QDBusPendingCallWatcher *>();QCOMPARE(watchers.size(),1);
        retained=watchers.first();QPointer<LogindSeat> old=second;
        owner.reset();QVERIFY(retained.isNull());QVERIFY(old.isNull());
        QTRY_COMPARE(object.replies,2);
        bus.unregisterObject(path);QVERIFY(bus.unregisterService(service));
    }
};
QTEST_GUILESS_MAIN(Probe)
#include "probe.moc"
