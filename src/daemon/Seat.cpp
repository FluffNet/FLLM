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
#include "ActiveDesktop.h"

#include "DaemonApp.h"
#include "MainConfigLoader.h"
#include "VirtualTerminal.h"

#include <QDebug>
#include <QDBusConnectionInterface>
#include <QFile>
#include <QTimer>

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
extern "C" int fllm_reuse_candidate(const char *, const char *, unsigned int, const char *, const char *);

namespace PLASMALOGIN
{
Seat::Seat(const QString &name, QObject *parent)
    : QObject(parent)
    , m_name(name)
{
    auto display = createDisplay();
    if (activeDesktopSession(m_name).isEmpty()) {
        setupAutoLogin(display);
        display->start();
    } else {
        // Starting KWin on an inactive VT can leave it without DRM outputs.
        // Keep the new manager ready, but wait until the existing desktop ends
        // before starting its compositor. Do not autologin again after upgrade.
        auto manager = new OrgFreedesktopLogin1ManagerInterface(Logind::serviceName(), Logind::managerPath(), QDBusConnection::systemBus(), this);
        connect(manager, &OrgFreedesktopLogin1ManagerInterface::SessionRemoved, this,
                [this, display, manager](const QString &, const QDBusObjectPath &) {
                    if (activeDesktopSession(m_name).isEmpty()) {
                        manager->disconnect(this);
                        manager->deleteLater();
                        display->start();
                    }
                });
        qInfo() << "Waiting for the active desktop to end before starting the greeter on" << m_name;
    }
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

QString Seat::reusableSessionId(const QString &user, const QString &type, QString *error)
{
    m_reusePin.clear();
    m_reuseType = type;
    const auto account = getpwnam(user.toUtf8().constData());
    if (!account) { *error = QStringLiteral("Cannot resolve the login account."); return {}; }
    const auto uid = account->pw_uid;
    OrgFreedesktopLogin1ManagerInterface manager(Logind::serviceName(), Logind::managerPath(), QDBusConnection::systemBus());
    auto reply = manager.ListSessions();
    reply.waitForFinished();
    if (reply.isError()) { *error = reply.error().message(); return {}; }
    QString selected;
    for (const SessionInfo &info : reply.value()) {
        if (info.userName != user) continue;
        OrgFreedesktopLogin1SessionInterface session(Logind::serviceName(), info.sessionPath.path(), QDBusConnection::systemBus());
        if (!session.isValid()) { *error = QStringLiteral("Session inventory changed during login."); return {}; }
        const QStringList fields{session.name(), QString::number(session.user().userId), session.seat().name,
            session.className(), session.type(), session.remote() ? QStringLiteral("1") : QStringLiteral("0"), session.state(),
            session.service(), QString::number(session.vTNr()), QString::number(session.leader()),
            QString::number(session.timestampMonotonic()), session.id()};
        if (session.lastError().isValid() || fields[0].isEmpty() || fields[3].isEmpty() || fields[6].isEmpty()) {
            *error = QStringLiteral("Could not verify session %1: %2 %3").arg(info.sessionId, session.lastError().name(), session.lastError().message()); return {};
        }
        const auto row = fields.join(QLatin1Char('\t'));
        const auto decision = fllm_reuse_candidate(row.toUtf8().constData(), user.toUtf8().constData(), uid,
                                                   m_name.toUtf8().constData(), type.toUtf8().constData());
        if (decision < 0 || (decision == 1 && !selected.isEmpty())) {
            *error = QStringLiteral("Existing desktop sessions are ambiguous or unsuitable for safe reuse. No second desktop was started.");
            return {};
        }
        if (decision == 1) {
            selected = info.sessionId;
            auto pin = fields;
            pin[6] = QStringLiteral("live"); // online -> active is not a new lifetime
            m_reusePin = pin.join(QLatin1Char('\t')) + info.sessionPath.path()
                + QDBusConnection::systemBus().interface()->serviceOwner(Logind::serviceName()).value();
        }
    }
    return selected;
}

QString Seat::revalidateReuse(const QString &user)
{
    const auto original = m_reusePin;
    QString error;
    const auto id = reusableSessionId(user, m_reuseType, &error);
    if (!error.isEmpty()) return error;
    if (id.isEmpty() || !fllm_reuse_same(original.toUtf8().constData(), m_reusePin.toUtf8().constData()))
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

std::optional<int> Seat::vtForSession(const QString &sessionId) const
{
    if (sessionId.isEmpty()) {
        return std::nullopt;
    }

    OrgFreedesktopLogin1ManagerInterface manager(Logind::serviceName(), Logind::managerPath(), QDBusConnection::systemBus());
    if (!manager.isValid()) {
        return std::nullopt;
    }

    auto sessionPath = manager.GetSession(sessionId);
    OrgFreedesktopLogin1SessionInterface session(Logind::serviceName(), sessionPath.value().path(), QDBusConnection::systemBus());
    return QStringView(session.tTY()).mid(3).toInt(); // we need to convert ttyN to N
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

    // Per-seat autologin overrides the global [Autologin] keys for a dedicated seat.
    // Resolve it here, after the configuration has been reloaded, rather than caching it
    // in Display's constructor.
    QString autologinUser;
    QString autologinSession;
    const bool firstLogin = tryLockFirstLogin();
    const KConfigGroup autologinGroup = PlasmaLogin::config()->config()->group(QStringLiteral("Autologin"));
    if (autologinGroup.hasGroup(m_name)) {
        const KConfigGroup seatGroup = autologinGroup.group(m_name);
        if (seatGroup.readEntry("Relogin", PlasmaLogin::config()->autologinRelogin()) || firstLogin) {
            autologinUser = seatGroup.readEntry("User", QString());
            autologinSession = seatGroup.readEntry("Session", QString());
            if (autologinUser.isEmpty()) {
                qWarning() << "Per-seat autologin: seat" << m_name << "is configured to autologin but names no User; it will be greeted.";
            } else {
                qInfo() << "Per-seat autologin: seat" << m_name << "configured for user" << autologinUser << "session" << autologinSession;
            }
        } else {
            qDebug() << "Per-seat autologin: seat" << m_name << "has a config subgroup but Relogin is off and this is not the first login; it will be greeted.";
        }
    } else if (PlasmaLogin::config()->autologinRelogin() || firstLogin) {
        autologinUser = PlasmaLogin::config()->autologinUser();
        autologinSession = PlasmaLogin::config()->autologinSession();
    }
    // Retained failure requires an explicit user attempt, never another autologin.
    if (!LoginFailure::call(4, m_name).isEmpty()) autologinUser.clear();
    display->setAutoLogin(autologinUser, autologinSession);
}

void Seat::displayStopped()
{
    Display *display = qobject_cast<Display *>(sender());
    std::optional<int> nextVt;
    nextVt = vtForSession(display->reuseSessionId());

    // remove display from list
    m_displays.removeAll(display);
    // delete display
    display->deleteLater();

    if (!display->reuseSessionId().isEmpty()) {
        // Do not create a replacement greeter (and switch its VT) over the
        // authenticated desktop. Subscribe before checking for logout.
        const auto retained = display->reuseSessionId();
        auto manager = new OrgFreedesktopLogin1ManagerInterface(Logind::serviceName(), Logind::managerPath(), QDBusConnection::systemBus(), this);
        auto resumeGreeter = [this, manager] {
            manager->disconnect(this);
            manager->deleteLater();
            if (m_displays.isEmpty() && activeDesktopSession(m_name).isEmpty()) createDisplay()->start();
        };
        connect(manager, &OrgFreedesktopLogin1ManagerInterface::SessionRemoved, this,
                [retained, resumeGreeter](const QString &id, const QDBusObjectPath &) { if (id == retained) resumeGreeter(); });
        auto check = manager->GetSession(retained);
        check.waitForFinished();
        if (check.isError()) resumeGreeter();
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
    // One first-login token per seat, so each seat independently gets its
    // first-boot login; the machine-global soft-reboot check stays on the
    // daemon (isFirstBoot).
    if (m_firstLoginLock) {
        return false;
    }
    m_firstLoginLock = true;
    return daemonApp->isFirstBoot();
}
}

#include "moc_Seat.cpp"
