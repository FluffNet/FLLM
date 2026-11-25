// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
// Actual Qt event/signal adapter. No display-power operation or native input.
#include <QtTest>
#include <QKeyEvent>
#include <QPointer>
#include "../../src/frontend/greeter/greetereventfilter.h"
class Filter:public GreeterEventFilter {public:using GreeterEventFilter::eventFilter;};
class Probe:public QObject {
    Q_OBJECT
private Q_SLOTS:
    void originalInputSignalsAndObserverDestruction() {
        for(auto type:{QEvent::MouseMove,QEvent::MouseButtonPress,QEvent::MouseButtonRelease,QEvent::TouchBegin,QEvent::TouchEnd,QEvent::Wheel}) {
            Filter filter;
            QSignalSpy activity(&filter,&Filter::interaction),key(&filter,&Filter::keyPressed);
            QEvent event(type);
            for(int i=0;i<1000;++i)QVERIFY(!filter.eventFilter(nullptr,&event));
            QCOMPARE(activity.count(),1000);QCOMPARE(key.count(),0);
            QPointer<Filter> doomed=new Filter;
            connect(doomed,&Filter::interaction,this,[&]{delete doomed.data();});
            QVERIFY(doomed->eventFilter(nullptr,&event));QVERIFY(!doomed);
        }
        Filter filter;QSignalSpy activity(&filter,&Filter::interaction),keys(&filter,&Filter::keyPressed);
        QKeyEvent press(QEvent::KeyPress,Qt::Key_A,Qt::NoModifier,QStringLiteral("a"));
        QVERIFY(!filter.eventFilter(nullptr,&press));QCOMPARE(activity.count(),0);QCOMPARE(keys.count(),1);
        QKeyEvent release(QEvent::KeyRelease,Qt::Key_A,Qt::NoModifier,QStringLiteral("a"));
        QVERIFY(!filter.eventFilter(nullptr,&release));QCOMPARE(keys.count(),1);
        QPointer<Filter> doomed=new Filter;
        connect(doomed,&Filter::keyPressed,this,[&]{delete doomed.data();});
        QVERIFY(doomed->eventFilter(nullptr,&press));QVERIFY(!doomed);
    }
};
QTEST_MAIN(Probe)
#include "probe.moc"
