// Modified by FluffNet LLC, 2026-11-16.
#include "LoginFailure.h"
// Modified by FluffNet LLC, 2026-10-29.
/***************************************************************************
 * SPDX-FileCopyrightText: 2014 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
 * SPDX-FileCopyrightText: 2013 Abdurrahman AVCI <abdurrahmanavci@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the
 * Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 ***************************************************************************/

#include "Seat.h"
#include "Identity.h"
#include "ActiveDesktop.h"
#include "ReuseInventory.h"

#include "DaemonApp.h"
#include "MainConfigLoader.h"
#include "VirtualTerminal.h"

#include <QDebug>
#include <QDBusConnectionInterface>
#include <QFile>
#include <QTimer>
#include <QPointer>

#include "Constants.h"
#include "config.h"
#include <KConfig>
#include <KSharedConfig>
#include <QDir>
#include <QFileInfo>

#include <Login1Manager.h>
#include <Login1Seat.h>
#include <Login1Session.h>
#include <functional>
#include <optional>
#include <unistd.h>
#include <pwd.h>
extern "C" bool fllm_reuse_same(const char *, const char *);

namespace PLASMALOGIN
{
Seat::Seat(const QString &name, QObject *parent)
    : QObject(parent)
    , m_name(name)
{
    QPointer<Display> display=createDisplay();
    if(!Logind::isAvailable()) {
        fllm_seat_policy_startup(m_policy.get(),0);
        setupAutoLogin(display);
        if(display)display->start();
        return;
    }
    auto manager=new OrgFreedesktopLogin1ManagerInterface(Logind::serviceName(),Logind::managerPath(),QDBusConnection::systemBus(),this);
    auto inspect=[this,display,manager] {
        if(!display)return;
        const int action=fllm_seat_policy_startup(m_policy.get(),activeDesktopState(m_name));
        if(!action)return;
        manager->disconnect(this);
        manager->deleteLater();
        QPointer<Seat> self(this);
        if(action==1)setupAutoLogin(display);
        if(self&&display)display->start();
    };
    // Subscribe before inspecting, so logout between startup and subscription
    // cannot leave the replacement manager waiting forever.
    connect(manager,&OrgFreedesktopLogin1ManagerInterface::SessionRemoved,this,
        [inspect](const QString &,const QDBusObjectPath &){inspect();});
    inspect();
}

Seat::~Seat()
{
    // Pending bus callbacks cannot recreate a display while this seat retires.
    for(auto child:children())child->disconnect(this);
    m_displays.clear();
    while(!children().isEmpty())delete children().first();
}

const QString &Seat::name() const
{
    return m_name;
}

bool Seat::isTtyInUse(const QString &tty) const
{
    if (!Logind::isAvailable()) {
        return false;
    }

    OrgFreedesktopLogin1ManagerInterface manager(Logind::serviceName(), Logind::managerPath(), QDBusConnection::systemBus());
    auto reply = manager.ListSessions();
    reply.waitForFinished();

    const auto info = reply.value();
    for (const SessionInfo &sessionInfo : info) {
        OrgFreedesktopLogin1SessionInterface session(Logind::serviceName(), sessionInfo.sessionPath.path(), QDBusConnection::systemBus());
        if (tty == session.tTY() && session.state() != QLatin1String("closing")) {
            qDebug() << "tty" << tty << "already in use by" << session.user().path.path() << session.state() << session.display() << session.desktop()
                     << session.vTNr();
            return true;
        }
    }

    return false;
}

VirtualTerminal::Terminal Seat::availableVt() const
{
    if (!isTtyInUse(QStringLiteral("tty%1").arg(PLASMALOGIN_INITIAL_VT))) {
        return VirtualTerminal::openVt(PLASMALOGIN_INITIAL_VT);
    }

    const auto vt = VirtualTerminal::currentVt();
    if (vt > 0 && !isTtyInUse(QStringLiteral("tty%1").arg(vt))) {
        return VirtualTerminal::openVt(vt);
    }

    return VirtualTerminal::setUpNewVt();
}

QString Seat::reusableSessionId(const QString &user, const QString &type, QString *error, QString *pin) const
{
    pin->clear();
    const Identity account(user);
    if (!account) { *error = QStringLiteral("Cannot resolve the login account."); return {}; }
    const auto uid = account.uid();
    const auto originalSeat=m_name;
    const auto inventory = readReuseInventory(QDBusConnection::systemBus(), Logind::serviceName(),
        user, uid, originalSeat, type);
    *error = inventory.error;
    *pin = inventory.pin;
    return inventory.id;
}

QString Seat::revalidateReuse(const QString &user, const QString &type, const QString &pin) const
{
    const Identity account(user);
    if (!account) return QStringLiteral("Cannot resolve the login account.");
    const auto originalSeat=m_name;
    const auto inventory = readReuseInventory(QDBusConnection::systemBus(), Logind::serviceName(),
        user, account.uid(), originalSeat, type, pin);
    if (!inventory.error.isEmpty()) return inventory.error;
    if (inventory.id.isEmpty() || !fllm_reuse_same(pin.toUtf8().constData(), inventory.pin.toUtf8().constData()))
        return QStringLiteral("The selected desktop ended or changed during authentication. Please try again.");
    return {};
}

QString Seat::activateSession(const QString &sessionId) const
{
    OrgFreedesktopLogin1ManagerInterface manager(Logind::serviceName(), Logind::managerPath(), QDBusConnection::systemBus());
    auto unlock = manager.UnlockSession(sessionId);
    unlock.waitForFinished();
    if (unlock.isError()) return unlock.error().name() + QStringLiteral(": ") + unlock.error().message();
    auto activate = manager.ActivateSession(sessionId);
    activate.waitForFinished();
    if (activate.isError()) return activate.error().name() + QStringLiteral(": ") + activate.error().message();
    return {};
}

Display *Seat::createDisplay()
{
    // create a new display
    qDebug() << "Adding new display...";
    Display *display = new Display(this);

    // restart display on stop
    connect(display, &Display::stopped, this, &Seat::displayStopped);

    // add display to the list
    m_displays << display;

    return display;
}

void Seat::setupAutoLogin(Display *display)
{
    PlasmaLogin::config()->load();

    const bool first=tryLockFirstLogin();
    const auto group=PlasmaLogin::config()->config()->group(QStringLiteral("Autologin"));
    const bool perSeat=group.hasGroup(m_name);
    const auto seat=group.group(m_name);
    const auto globalUser=PlasmaLogin::config()->autologinUser(),globalSession=PlasmaLogin::config()->autologinSession();
    const auto seatUser=seat.readEntry("User",QString()),seatSession=seat.readEntry("Session",QString());
    const FllmAutoLogin selection{first,perSeat,PlasmaLogin::config()->autologinRelogin(),
        seat.readEntry("Relogin",PlasmaLogin::config()->autologinRelogin()),!LoginFailure::call(4,m_name).isEmpty(),
        rustText(globalUser),rustText(globalSession),rustText(seatUser),rustText(seatSession)};
    fllm_seat_policy_autologin(m_policy.get(),&selection);
    const auto user=qtText(fllm_seat_policy_text(m_policy.get(),0));
    const auto session=qtText(fllm_seat_policy_text(m_policy.get(),1));
    display->setAutoLogin(user,session);
}

void Seat::displayStopped()
{
    Display *display = qobject_cast<Display *>(sender());
    if(!display||!m_displays.contains(display))return;
    const auto retained=display->reuseSessionId();
    std::optional<int> nextVt;

    // remove display from list
    m_displays.removeAll(display);
    // delete display
    display->deleteLater();

    if(!retained.isEmpty()) {
        const auto generation=fllm_seat_policy_wait(m_policy.get(),rustText(retained));
        if(!generation)return;
        auto manager=new OrgFreedesktopLogin1ManagerInterface(Logind::serviceName(),Logind::managerPath(),QDBusConnection::systemBus(),this);
        auto resume=[this,manager,generation] {
            if(!fllm_seat_policy_resume(m_policy.get(),generation,activeDesktopState(m_name),m_displays.isEmpty()))return;
            manager->disconnect(this);
            manager->deleteLater();
            createDisplay()->start();
        };
        connect(manager,&OrgFreedesktopLogin1ManagerInterface::SessionRemoved,this,
            [this,generation,resume](const QString &id,const QDBusObjectPath &) {
                fllm_seat_policy_removed(m_policy.get(),generation,rustText(id));
                resume();
            });
        QPointer<Seat> self(this);
        QPointer<OrgFreedesktopLogin1ManagerInterface> original(manager);
        auto check=manager->GetSession(retained);
        check.waitForFinished();
        if(!self||!original)return;
        const bool missing=check.isError()&&check.error().name()==QLatin1String("org.freedesktop.login1.NoSuchSession");
        fllm_seat_policy_probe(m_policy.get(),generation,missing);
        if(check.isError()&&!missing)qWarning()<<"Retained desktop observation unavailable:"<<check.error().name()<<check.error().message();
        resume();
        return;
    }

    // restart otherwise, unless the system is shutting down anyway
    if (m_displays.isEmpty()) {
        OrgFreedesktopLogin1ManagerInterface manager(Logind::serviceName(), Logind::managerPath(), QDBusConnection::systemBus());
        if (!Logind::isAvailable() || !manager.preparingForShutdown()) {
            auto display = createDisplay();
            setupAutoLogin(display);
            display->start();
        }
    }
    // If there is still a session running on some display,
    // switch to last display in display vector.
    // Set vt_auto to true, so let the kernel handle the
    // vt switch automatically (VT_AUTO).
    else if (!nextVt) {
        int disp = m_displays.last()->terminalId();
        if (disp != -1) {
            nextVt = disp;
        }
    }

    if (nextVt) {
        VirtualTerminal::jumpToVt(*nextVt, true);
    }
}

bool Seat::canTTY()
{
    OrgFreedesktopLogin1ManagerInterface manager(Logind::serviceName(), Logind::managerPath(), QDBusConnection::systemBus());
    if (manager.isValid()) {
        auto seatPath = manager.GetSeat(m_name);
        OrgFreedesktopLogin1SeatInterface seatIface(Logind::serviceName(), seatPath.value().path(), QDBusConnection::systemBus());
        if (seatIface.property("CanTTY").isValid()) {
            return seatIface.canTTY();
        }
    }

    return m_name.compare(QStringLiteral("seat0"), Qt::CaseInsensitive) == 0 && access(VirtualTerminal::defaultVtPath, F_OK) == 0;
}

bool Seat::tryLockFirstLogin()
{
    // Claim before the potentially reentrant bus read; never give this seat a
    // second first-login token, even when the original read was unavailable.
    return fllm_seat_policy_first(m_policy.get())&&daemonApp->isFirstBoot();
}
}

#include "moc_Seat.cpp"
