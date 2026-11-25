// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
// Actual SeatManager/Qt deletion boundary with an inert Seat. No bus service,
// authentication, VT or desktop is created by this fixture.
#include <QtTest>
#include <functional>
#include "SeatManager.h"
#include "Seat.h"
#include "DaemonApp.h"
static int live=0,peak=0,created=0;
static std::function<void()> duringCreate,duringDestroy;
namespace PLASMALOGIN {
Seat::Seat(const QString &name,QObject *parent):QObject(parent),m_name(name){++live;++created;peak=qMax(peak,live);if(duringCreate)duringCreate();}
Seat::~Seat(){if(duringDestroy)duringDestroy();--live;}
void Seat::displayStopped(){qFatal("no display in seat retirement fixture");}
Display *Seat::createDisplay(){qFatal("no desktop creation in seat retirement fixture");}
bool Display::start(){qFatal("no desktop start in seat retirement fixture");}
DaemonApp *DaemonApp::self=nullptr;
SeatManager *DaemonApp::seatManager() const{qFatal("no daemon in seat retirement fixture");}
}
using PLASMALOGIN::SeatManager;
class SeatRetirementTest:public QObject {
    Q_OBJECT
private slots:
    void init(){QCOMPARE(live,0);peak=created=0;duringCreate={};duringDestroy={};}
    void noReplacementUntilOriginalDestructionCompletes(){
        SeatManager manager;manager.createSeat(QStringLiteral("fixture"));QCOMPARE(created,1);
        manager.createSeat(QStringLiteral("fixture"));QCOMPARE(created,1);
        duringDestroy=[&]{manager.createSeat(QStringLiteral("fixture"));QCOMPARE(created,1);QCoreApplication::processEvents();};
        manager.removeSeat(QStringLiteral("fixture"));manager.createSeat(QStringLiteral("fixture"));QCOMPARE(created,1);
        QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);QCOMPARE(live,0);
        duringDestroy={};manager.createSeat(QStringLiteral("fixture"));QCOMPARE(created,2);QCOMPARE(peak,1);
    }
    void removalDuringOriginalConstructionCannotAllocateSecondSeat(){
        SeatManager manager;
        duringCreate=[&]{manager.removeSeat(QStringLiteral("fixture"));manager.createSeat(QStringLiteral("fixture"));};
        manager.createSeat(QStringLiteral("fixture"));QCOMPARE(created,1);
        duringCreate={};manager.createSeat(QStringLiteral("fixture"));QCOMPARE(created,1);
        QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);QCOMPARE(live,0);
        manager.createSeat(QStringLiteral("fixture"));QCOMPARE(created,2);QCOMPARE(peak,1);
    }
    void shutdownRejectsReentrantCreationAndPendingDeletion(){
        auto manager=new SeatManager;manager->createSeat(QStringLiteral("fixture"));
        duringDestroy=[&]{manager->createSeat(QStringLiteral("other"));QCOMPARE(created,1);};
        manager->removeSeat(QStringLiteral("fixture"));delete manager;
        duringDestroy={};QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        QCOMPARE(live,0);QCOMPARE(created,1);
    }
};
QTEST_GUILESS_MAIN(SeatRetirementTest)
#include "manager.moc"
