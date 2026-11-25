// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
// Actual Display/Qt event bridge. Seat discovery and greeter side effects are
// inert stand-ins; this does not authenticate, open a VT or launch a desktop.
#include <QtTest>
#include <QTemporaryDir>
#include <KConfigGroup>
#include <KSharedConfig>
#include "Display.h"
#include "Seat.h"
#include "Greeter.h"
#include "DaemonApp.h"
#include "DisplayManager.h"
#include <functional>
using namespace PLASMALOGIN;
static int starts=0,stops=0,lookups=0;
static std::function<void()> duringLookup;
namespace PLASMALOGIN {
Seat::Seat(const QString &name,QObject *parent):QObject(parent),m_name(name){}
Seat::~Seat()=default;
const QString &Seat::name() const{return m_name;}
bool Seat::canTTY(){return false;}
VirtualTerminal::Terminal Seat::availableVt() const{qFatal("fixture cannot allocate a VT");}
QString Seat::reusableSessionId(const QString &,const QString &,QString *error,QString *pin) const{
    pin->clear();
    ++lookups; if(duringLookup)duringLookup(); *error=QStringLiteral("fixture unavailable inventory");return {};
}
QString Seat::revalidateReuse(const QString &,const QString &,const QString &) const{qFatal("fixture cannot authorize reuse");}
QString Seat::activateSession(const QString &,const std::function<bool()> &) const{qFatal("fixture cannot activate");}
void Seat::displayStopped(){qFatal("fixture cannot restart a display");}
Greeter::Greeter(Display *display):QObject(display),m_display(display){}
Greeter::~Greeter()=default;
void Greeter::setSocket(const QString &socket){m_socket=socket;}
bool Greeter::start(){++starts;return false;}
void Greeter::stop(){++stops;}
bool Greeter::isRunning() const{return false;}
void Greeter::onRequestChanged(){}
void Greeter::onSessionStarted(bool){}
void Greeter::onHelperFinished(Auth::HelperExitStatus){}
void Greeter::authInfo(const QString &,Auth::Info){}
void Greeter::authError(const QString &,Auth::Error){}
DaemonApp *DaemonApp::self=nullptr;
DisplayManager *DaemonApp::displayManager() const{qFatal("fixture cannot start authentication");}
int DaemonApp::newSessionId(){qFatal("fixture cannot create a session");}
QString DisplayManager::seatPath(const QString &){qFatal("fixture has no seat path");}
QString DisplayManager::sessionPath(const QString &){qFatal("fixture has no session path");}
}
using LoginDisplay=PLASMALOGIN::Display;
class DisplayLifetimeTest:public QObject {
    Q_OBJECT
    QTemporaryDir directory;
    Session session() {
        auto config=KSharedConfig::openConfig(directory.filePath(QStringLiteral("wayland-sessions/fixture.desktop")),KConfig::SimpleConfig);
        config->group(QStringLiteral("Desktop Entry")).writeEntry("Exec",QStringLiteral("never-executed"));
        config->sync();
        return Session::create(Session::WaylandSession,QStringLiteral("fixture.desktop"));
    }
private slots:
    void initTestCase(){QVERIFY(directory.isValid());qputenv("XDG_DATA_HOME",directory.path().toUtf8());QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("wayland-sessions"))));}
    void init(){starts=stops=lookups=0;duringLookup={};}
    void originalDefinitionSurvivesConfigReplacementAndCopy(){
        const auto original=session();QVERIFY(original.isValid());auto copy=original;
        auto config=KSharedConfig::openConfig(directory.filePath(QStringLiteral("wayland-sessions/fixture.desktop")),KConfig::SimpleConfig);
        config->group(QStringLiteral("Desktop Entry")).writeEntry("Exec",QStringLiteral("replacement"));config->sync();
        const auto replacement=Session::create(Session::WaylandSession,QStringLiteral("fixture"));
        QCOMPARE(copy.exec(),QStringLiteral("never-executed"));QCOMPARE(original.exec(),copy.exec());QCOMPARE(replacement.exec(),QStringLiteral("replacement"));
        QCOMPARE(copy.xdgSessionType(),QStringLiteral("wayland"));auto moved=std::move(copy);QVERIFY(!copy.isValid());QVERIFY(copy.exec().isEmpty());QVERIFY(moved.isValid());QVERIFY(!Session::create(Session::Type(99),QStringLiteral("fixture")).isValid());
    }
    void stoppedQueueCannotStartGreeter(){
        Seat seat(QStringLiteral("fixture-seat"));LoginDisplay display(&seat);
        QSignalSpy stopped(&display,&LoginDisplay::stopped);
        QVERIFY(display.start());display.stop();display.stop();
        QCoreApplication::processEvents();QCOMPARE(starts,0);QCOMPARE(stops,1);QCOMPARE(stopped.size(),1);
    }
    void intentionalDestructionDoesNotRequestReplacement(){
        Seat seat(QStringLiteral("fixture-seat"));auto display=new LoginDisplay(&seat);
        int notifications=0;connect(display,&LoginDisplay::stopped,this,[&]{++notifications;});
        QVERIFY(display->start());delete display;
        QCoreApplication::processEvents();QCOMPARE(starts,0);QCOMPARE(stops,1);QCOMPARE(notifications,0);
    }
    void immediateStopObserverCanDestroyDisplay(){
        Seat seat(QStringLiteral("fixture-seat"));QPointer<LoginDisplay> display=new LoginDisplay(&seat);
        QVERIFY(display->start());connect(display,&LoginDisplay::stopped,this,[&]{delete display.data();});
        display->stop();QVERIFY(!display);QCoreApplication::processEvents();QCOMPARE(starts,0);QCOMPARE(stops,1);
    }
    void invalidLoginObserverCanDestroyDisplay(){
        Seat seat(QStringLiteral("fixture-seat"));QPointer<LoginDisplay> display=new LoginDisplay(&seat);
        QVERIFY(display->start());connect(display,&LoginDisplay::loginFailed,this,[&]{delete display.data();});
        display->login(nullptr,QStringLiteral("fixture-user"),QStringLiteral("dummy"),Session());
        QVERIFY(!display);QCoreApplication::processEvents();QCOMPARE(starts,0);QCOMPARE(lookups,0);
    }
    void retiredDuringDiscoveryCannotStartAuthentication(){
        for(bool destroy:{false,true}){
            Seat seat(QStringLiteral("fixture-seat"));QPointer<LoginDisplay> display=new LoginDisplay(&seat);
            QVERIFY(display->start());
            duringLookup=[&]{if(destroy)delete display.data();else display->stop();};
            display->login(nullptr,QStringLiteral("fixture-user"),QStringLiteral("dummy"),session());
            if(display){QVERIFY(!display->findChild<Auth *>()->isActive());delete display.data();}
            QCoreApplication::processEvents();QCOMPARE(starts,0);
        }
        QCOMPARE(lookups,2);
    }
};
QTEST_GUILESS_MAIN(DisplayLifetimeTest)
#include "probe.moc"
