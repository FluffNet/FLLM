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

#ifndef PLASMALOGIN_SEATMANAGER_H
#define PLASMALOGIN_SEATMANAGER_H

#include <QDBusObjectPath>
#include <QHash>
#include <QObject>
#include "core.h"
#include <memory>

namespace PLASMALOGIN
{
class Seat;
class LogindSeat;

class SeatManager : public QObject
{
    Q_OBJECT
public:
    explicit SeatManager(QObject *parent = 0)
        : QObject(parent)
    {
    }

    ~SeatManager() override;
    void initialize();
    void createSeat(const QString &name);
    void removeSeat(const QString &name);
    void switchToGreeter(const QString &seat);

Q_SIGNALS:
    void seatCreated(const QString &name);
    void seatRemoved(const QString &name);

private Q_SLOTS:
    void logindSecureAttentionKey(const QString &name, const QDBusObjectPath &objectPath);
    void logindSeatAdded(const QString &name, const QDBusObjectPath &objectPath);
    void logindSeatRemoved(const QString &name, const QDBusObjectPath &objectPath);

private:
    void disposeSeat(const QString &,Seat *,uint64_t);
    void addSystemSeat(const QString &,const QDBusObjectPath &,bool);
    std::unique_ptr<FllmSeats,decltype(&fllm_seats_free)> m_state{fllm_seats_new(),fllm_seats_free};
    QHash<QString, Seat *> m_seats; // these will exist only for graphical seats
    QHash<QString, LogindSeat *> m_systemSeats; // these will exist for all seats
};
}

#endif // PLASMALOGIN_SEATMANAGER_H
