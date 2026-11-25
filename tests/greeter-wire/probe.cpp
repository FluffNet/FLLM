// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include "GreeterWire.h"
#include "GreeterProxy.h"
#include <QDataStream>
#include <QLocalServer>
#include <QTest>
#include <QSignalSpy>
#include <QUuid>
#include <memory>
class Probe:public QObject {
    Q_OBJECT
private slots:
    void qtWireDifferential() {
        for(bool daemon:{false,true})for(quint32 kind=0;kind<(daemon?6u:5u);++kind) {
            QByteArray packet;QDataStream stream(&packet,QIODevice::WriteOnly);
            const QString unicode=QString::fromUtf8("abc אבג 🐱\n");
            stream<<kind;
            if(daemon) {
                if(kind==2||kind==5)stream<<unicode;
                if(kind==3)stream<<quint32(0xffffffff)<<unicode;
                if(kind==4)stream<<quint32(0xffffffff)<<qint64(-2);
            } else {
                if(kind==1)stream<<unicode<<QStringLiteral("dummy password")<<quint32(1)<<QStringLiteral("plasma.desktop");
                if(kind==2||kind==3)stream<<quint32(0xffffffff)<<unicode;
                if(kind==4)stream<<unicode;
            }
            for(qsizetype split=0;split<packet.size();++split) {
                std::unique_ptr<FllmGreeterWire,decltype(&fllm_greeter_wire_free)> reader(fllm_greeter_wire_new(daemon),fllm_greeter_wire_free);
                QVERIFY(fllm_greeter_wire_feed(reader.get(),{reinterpret_cast<const unsigned char *>(packet.constData()),size_t(split)}));
                QCOMPARE(fllm_greeter_wire_next(reader.get()),0);
                QVERIFY(fllm_greeter_wire_feed(reader.get(),{reinterpret_cast<const unsigned char *>(packet.constData()+split),size_t(packet.size()-split)}));
                QCOMPARE(fllm_greeter_wire_next(reader.get()),int(kind+1));
                if((daemon&&(kind==2||kind==3||kind==5))||(!daemon&&kind>0))QCOMPARE(qtText(fllm_greeter_wire_text(reader.get(),0)),unicode);
                if((daemon&&(kind==3||kind==4))||(!daemon&&(kind==2||kind==3)))QCOMPARE(fllm_greeter_wire_number(reader.get(),0),qint64(0xffffffff));
                if(daemon&&kind==4)QCOMPARE(fllm_greeter_wire_number(reader.get(),1),qint64(-2));
                QCOMPARE(fllm_greeter_wire_next(reader.get()),0);
            }
        }
    }
    void actualProxyPartialDetailsAndObserverDestruction() {
        QLocalServer server;
        QVERIFY(server.listen(QStringLiteral("fllm-wire-")+QUuid::createUuid().toString(QUuid::Id128)));
        qputenv("SDDM_SOCKET",server.fullServerName().toUtf8());
        QPointer<PLASMALOGIN::GreeterProxy> proxy=new PLASMALOGIN::GreeterProxy;
        QTRY_VERIFY(server.hasPendingConnections());
        auto *peer=server.nextPendingConnection();QVERIFY(peer);
        GreeterWire incoming(peer,false);
        int code=0;QTRY_VERIFY(code!=0||(code=incoming.next())!=0);QCOMPARE(code,1); // unchanged actual proxy Connect
        QSignalSpy changed(proxy,&PLASMALOGIN::GreeterProxy::failureDetailsChanged);
        QByteArray packet;QDataStream stream(&packet,QIODevice::WriteOnly);
        const QString details=QString::fromUtf8("שגיאה\nOriginal error 64");
        stream<<quint32(5)<<details;
        peer->write(packet.left(packet.size()-1));peer->flush();QTest::qWait(30);
        QCOMPARE(changed.count(),0);
        peer->write(packet.right(1));peer->flush();QTRY_COMPARE(changed.count(),1);
        QCOMPARE(proxy->failureDetails(),details);
        proxy->dismissFailure();
        code=0;
        QTRY_VERIFY(code!=0||(code=incoming.next())!=0);QCOMPARE(code,5);QCOMPARE(incoming.text(0),details);
        connect(proxy,&PLASMALOGIN::GreeterProxy::loginSucceeded,proxy,[proxy]{delete proxy;});
        QByteArray results;QDataStream reply(&results,QIODevice::WriteOnly);reply<<quint32(0)<<quint32(1);
        peer->write(results);peer->flush();QTRY_VERIFY(proxy.isNull());
    }
    void nullStringAndOversizedDeclaration() {
        QByteArray packet;QDataStream stream(&packet,QIODevice::WriteOnly);stream<<quint32(4)<<QString();
        std::unique_ptr<FllmGreeterWire,decltype(&fllm_greeter_wire_free)> reader(fllm_greeter_wire_new(false),fllm_greeter_wire_free);
        QVERIFY(fllm_greeter_wire_feed(reader.get(),{reinterpret_cast<const unsigned char *>(packet.constData()),size_t(packet.size())}));
        QCOMPARE(fllm_greeter_wire_next(reader.get()),5);QVERIFY(qtText(fllm_greeter_wire_text(reader.get(),0)).isEmpty());
        QByteArray bad;QDataStream declaration(&bad,QIODevice::WriteOnly);declaration<<quint32(4)<<quint32(0x7ffffffe);
        QVERIFY(fllm_greeter_wire_feed(reader.get(),{reinterpret_cast<const unsigned char *>(bad.constData()),size_t(bad.size())}));
        QCOMPARE(fllm_greeter_wire_next(reader.get()),-1);
    }
};
QTEST_GUILESS_MAIN(Probe)
#include "probe.moc"
