// Modified by FluffNet LLC, 2026-10-29.
/***************************************************************************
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

#include "SeatManager.h"

#include "DaemonApp.h"
#include "Seat.h"
#include "LogindSeat.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QPointer>

#include "LogindDBusTypes.h"
#include <Login1Manager.h>
#include <Login1Session.h>

namespace PLASMALOGIN
{

SeatManager::~SeatManager()
{
    // Child display teardown may process events. Keep Rust alive, reject new
    // registrations, and destroy pending bus watchers before releasing its state.
    fllm_seats_shutdown(m_state.get());
    m_seats.clear();
    m_systemSeats.clear();
    while (!children().isEmpty()) delete children().first();
}

void SeatManager::initialize()
{
    if (!fllm_seats_initialize(m_state.get())) return;
    if (!Logind::isAvailable()) {
        // if we don't have logind/CK2, just create a single seat immediately and don't do any other connections
        createSeat(QStringLiteral("seat0"));
        return;
    }

    auto logind = new OrgFreedesktopLogin1ManagerInterface(Logind::serviceName(), Logind::managerPath(), QDBusConnection::systemBus(), this);
    connect(logind, &OrgFreedesktopLogin1ManagerInterface::SeatNew, this, &SeatManager::logindSeatAdded);
    connect(logind, &OrgFreedesktopLogin1ManagerInterface::SeatRemoved, this, &SeatManager::logindSeatRemoved);
    connect(logind, &OrgFreedesktopLogin1ManagerInterface::SecureAttentionKey, this, &SeatManager::logindSecureAttentionKey);

    QDBusPendingReply<NamedSeatPathList> reply = logind->ListSeats();

    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(reply, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, reply]() {
        watcher->deleteLater();
        const auto seats = reply.value();
        for (const NamedSeatPath &seat : seats) {
            addSystemSeat(seat.name, seat.path, true);
        }
        fllm_seats_snapshot_end(m_state.get());
    });


}

void SeatManager::createSeat(const QString &name)
{
    const auto token=fllm_seats_begin(m_state.get(),rustText(name));
    if (!token) return;
    // create a seat
    Seat *seat = new Seat(name, this);

    if (!fllm_seats_matches(m_state.get(),rustText(name),token)) { disposeSeat(name,seat,token); return; }
    // add to the list
    m_seats.insert(name, seat);

    // emit signal
    emit seatCreated(name);
}

void SeatManager::removeSeat(const QString &name)
{
    const auto token=fllm_seats_end(m_state.get(),rustText(name));
    // check if seat exists
    if (!m_seats.contains(name)) {
        return;
    }

    // remove from the list
    Seat *seat = m_seats.take(name);

    // delete seat
    disposeSeat(name,seat,token);

    // emit signal
    emit seatRemoved(name);
}

void SeatManager::disposeSeat(const QString &name,Seat *seat,uint64_t token)
{
    // QObject::destroyed follows the Seat's explicit child teardown. The current
    // graphical state is rechecked in Rust; an old callback cannot end a new seat.
    connect(seat,&QObject::destroyed,this,[this,name,token] {
        if(fllm_seats_drained(m_state.get(),rustText(name),token))createSeat(name);
    });
    seat->deleteLater();
}

void SeatManager::switchToGreeter(const QString &name)
{
    // check if seat exists
    if (!m_seats.contains(name)) {
        return;
    }

    QPointer<SeatManager> original(this);
    QPointer<Seat> originalSeat(m_seats.value(name));
    const auto current=[original,originalSeat,name] {
        return original && originalSeat && original->m_seats.value(name)==originalSeat;
    };
    // Switch to existing greeter session if available
    if (Logind::isAvailable()) {
        OrgFreedesktopLogin1ManagerInterface manager(Logind::serviceName(), Logind::managerPath(), QDBusConnection::systemBus());
        auto reply = manager.ListSessions();
        reply.waitForFinished();

        if(!current())return;
        for (const SessionInfo &s : reply.value()) {
            if (fllm_seat_greeter_user(rustText(s.userName))) {
                OrgFreedesktopLogin1SessionInterface session(Logind::serviceName(), s.sessionPath.path(), QDBusConnection::systemBus());
                const auto service=session.service();
                if(!current())return;
                const auto seat=session.seat().name;
                if(!current())return;
                if (fllm_seat_greeter_match(rustText(service),rustText(seat),rustText(name))) {
                    session.Activate();
                    return;
                }
            }
        }
    }

    // switch to greeter
    if(!current())return;
    auto display = originalSeat->createDisplay();
    display->start();
}

void PLASMALOGIN::SeatManager::logindSecureAttentionKey(const QString &name, const QDBusObjectPath &objectPath)
{
    Q_UNUSED(objectPath);
    daemonApp->seatManager()->switchToGreeter(name);
}

void SeatManager::logindSeatAdded(const QString &name,const QDBusObjectPath &path)
{
    addSystemSeat(name,path,false);
}
void SeatManager::addSystemSeat(const QString &name,const QDBusObjectPath &path,bool snapshot)
{
    const auto token=fllm_seats_add(m_state.get(),rustText(name),rustText(path.path()),snapshot);
    if (!token) return;
    if (auto old=m_systemSeats.take(name)) {
        old->disconnect(this);
        old->deleteLater();
        removeSeat(name);
    }
    auto node=new LogindSeat(m_state.get(),token,name,path.path(),QDBusConnection::systemBus(),Logind::serviceName(),Logind::seatIfaceName(),this);
    connect(node,&LogindSeat::canGraphicalChanged,this,[this,node](bool graphical){
        if (graphical)createSeat(node->name()); else removeSeat(node->name());
    });
    m_systemSeats.insert(name,node);
}
void SeatManager::logindSeatRemoved(const QString &name,const QDBusObjectPath &path)
{
    if (!fllm_seats_remove(m_state.get(),rustText(name),rustText(path.path()))) return;
    delete m_systemSeats.take(name);
    removeSeat(name);
}

}

#include "moc_SeatManager.cpp"
