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

#include "DisplayManager.h"

#include "DaemonApp.h"
#include "SeatManager.h"

#include "displaymanageradaptor.h"
#include "seatadaptor.h"
#include "sessionadaptor.h"

const QString DISPLAYMANAGER_SERVICE = QStringLiteral("org.freedesktop.DisplayManager");
const QString DISPLAYMANAGER_PATH = QStringLiteral("/org/freedesktop/DisplayManager");

namespace PLASMALOGIN
{
DisplayManager::DisplayManager(QObject *parent)
    : QObject(parent)
{
    // create adaptor
    new DisplayManagerAdaptor(this);

    // register object
    QDBusConnection connection = QDBusConnection::systemBus();
    connection.registerService(DISPLAYMANAGER_SERVICE);
    connection.registerObject(DISPLAYMANAGER_PATH, this);
}

DisplayManager::~DisplayManager()
{
    // Destroy registered Qt adapters before their original Rust inventory.
    const auto objects=m_objects;
    m_objects.clear();
    for(auto object:objects) delete object.data();
}

QString DisplayManager::seatPath(const QString &name)
{
    std::unique_ptr<const FllmDisplayRow,decltype(&fllm_display_row_free)> row(fllm_display_path_new(rustText(name),true),fllm_display_row_free);
    return qtText(fllm_display_row_text(row.get(),1));
}
QString DisplayManager::sessionPath(const QString &name)
{
    std::unique_ptr<const FllmDisplayRow,decltype(&fllm_display_row_free)> row(fllm_display_path_new(rustText(name),false),fllm_display_row_free);
    return qtText(fllm_display_row_text(row.get(),1));
}
ObjectPathList DisplayManager::Seats() const
{
    ObjectPathList result;
    for(size_t i=0;i<fllm_display_inventory_count(m_inventory.get());++i) {
        const auto path=qtText(fllm_display_inventory_path(m_inventory.get(),i,0,rustText(QString())));
        if(!path.isEmpty())result.append(ObjectPath(path));
    }
    return result;
}
ObjectPathList DisplayManager::Sessions(DisplayManagerSeat *seat) const
{
    ObjectPathList result;
    const auto name=seat?seat->Name():QString();
    for(size_t i=0;i<fllm_display_inventory_count(m_inventory.get());++i) {
        const auto path=qtText(fllm_display_inventory_path(m_inventory.get(),i,1,rustText(name)));
        if(!path.isEmpty())result.append(ObjectPath(path));
    }
    return result;
}
void DisplayManager::add(uint32_t kind,const QString &name,const QString &seat,const QString &user)
{
    const auto row=fllm_display_inventory_add(m_inventory.get(),kind,rustText(name),rustText(seat),rustText(user));
    if(!row)return;
    const auto token=fllm_display_row_token(row);
    const auto path=qtText(fllm_display_row_text(row,1));
    QObject *object=kind==0?static_cast<QObject *>(new DisplayManagerSeat(row,this)):static_cast<QObject *>(new DisplayManagerSession(row,this));
    m_objects.insert(token,object);
    if(kind==0)Q_EMIT SeatAdded(ObjectPath(path));
    else Q_EMIT SessionAdded(ObjectPath(path));
}
void DisplayManager::remove(uint32_t kind,const QString &name)
{
    std::unique_ptr<const FllmDisplayRow,decltype(&fllm_display_row_free)> row(fllm_display_inventory_remove(m_inventory.get(),kind,rustText(name)),fllm_display_row_free);
    if(!row)return;
    const auto path=qtText(fllm_display_row_text(row.get(),1));
    const auto original=m_objects.take(fllm_display_row_token(row.get()));
    QDBusConnection::systemBus().unregisterObject(path);
    if(original)original->deleteLater();
    if(kind==0)Q_EMIT SeatRemoved(ObjectPath(path));
    else Q_EMIT SessionRemoved(ObjectPath(path));
}
void DisplayManager::AddSeat(const QString &name){add(0,name,{},{});}
void DisplayManager::RemoveSeat(const QString &name){remove(0,name);}
void DisplayManager::AddSession(const QString &name,const QString &seat,const QString &user){add(1,name,seat,user);}
void DisplayManager::RemoveSession(const QString &name){remove(1,name);}

DisplayManagerSeat::DisplayManagerSeat(const FllmDisplayRow *row, QObject *parent)
    : QObject(parent)
    , m_row(row,fllm_display_row_free)
{
    // create adaptor
    new SeatAdaptor(this);

    // register object
    QDBusConnection connection = QDBusConnection::systemBus();
    connection.registerService(DISPLAYMANAGER_SERVICE);
    connection.registerObject(Path(), this);
}

QString DisplayManagerSeat::Name() const
{
    return qtText(fllm_display_row_text(m_row.get(),0));
}

QString DisplayManagerSeat::Path() const
{
    return qtText(fllm_display_row_text(m_row.get(),1));
}

void DisplayManagerSeat::SwitchToGreeter()
{
    daemonApp->seatManager()->switchToGreeter(Name());
}

void DisplayManagerSeat::SwitchToGuest(const QString & /*session*/)
{
    // TODO: IMPLEMENT
}

void DisplayManagerSeat::SwitchToUser(const QString & /*user*/, const QString & /*session*/)
{
    // TODO: IMPLEMENT
}

void DisplayManagerSeat::Lock()
{
    // TODO: IMPLEMENT
}

ObjectPathList DisplayManagerSeat::Sessions()
{
    return daemonApp->displayManager()->Sessions(this);
}

DisplayManagerSession::DisplayManagerSession(const FllmDisplayRow *row, QObject *parent)
    : QObject(parent)
    , m_row(row,fllm_display_row_free)
{
    // create adaptor
    new SessionAdaptor(this);

    // register object
    QDBusConnection connection = QDBusConnection::systemBus();
    connection.registerService(DISPLAYMANAGER_SERVICE);
    connection.registerObject(Path(), this);
}

QString DisplayManagerSession::Name() const
{
    return qtText(fllm_display_row_text(m_row.get(),0));
}

QString DisplayManagerSession::Path() const
{
    return qtText(fllm_display_row_text(m_row.get(),1));
}

QString DisplayManagerSession::Seat() const
{
    return qtText(fllm_display_row_text(m_row.get(),2));
}

void DisplayManagerSession::Lock()
{
    // TODO: IMPLEMENT
}

ObjectPath DisplayManagerSession::SeatPath() const
{
    return ObjectPath(qtText(fllm_display_row_text(m_row.get(),4)));
}

QString DisplayManagerSession::User() const
{
    return qtText(fllm_display_row_text(m_row.get(),3));
}
}

#include "moc_DisplayManager.cpp"
