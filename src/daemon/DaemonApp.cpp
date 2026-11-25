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

#include "DaemonApp.h"

#include "DisplayManager.h"
#include "SeatManager.h"
#include <KSignalHandler>

#include "MessageHandler.h"

#include <QDBusConnectionInterface>
#include <QDebug>
#include <QTimer>

#include <iostream>
#include <signal.h>

namespace PLASMALOGIN
{
DaemonApp *DaemonApp::self = nullptr;

DaemonApp::DaemonApp(int &argc, char **argv)
    : QCoreApplication(argc, argv)
{
    // point instance to this
    self = this;

    qInstallMessageHandler(PLASMALOGIN::DaemonMessageHandler);

    // log message
    qDebug() << "Initializing...";

    // create display manager
    m_displayManager = new DisplayManager(this);

    // create seat manager
    m_seatManager = new SeatManager(this);

    // connect with display manager
    connect(m_seatManager, &SeatManager::seatCreated, m_displayManager, &DisplayManager::AddSeat);
    connect(m_seatManager, &SeatManager::seatRemoved, m_displayManager, &DisplayManager::RemoveSeat);

    // watch SIGINT and SIGTERM and quit on receipt
    auto sig = KSignalHandler::self();
    sig->watchSignal(SIGINT);
    sig->watchSignal(SIGTERM);
    connect(sig, &KSignalHandler::signalReceived, this, [this](int s) {
        if (s == SIGINT || s == SIGTERM) {
            this->quit();
        }
    });
    // log message
    qDebug() << "Starting...";

    // initialize seats only after signals are connected
    m_seatManager->initialize();
}

DisplayManager *DaemonApp::displayManager() const
{
    return m_displayManager;
}

SeatManager *DaemonApp::seatManager() const
{
    return m_seatManager;
}

int DaemonApp::newSessionId()
{
    const int id=fllm_manager_policy_session(m_policy.get());
    if(id<0)qFatal("Manager session identifier space exhausted");
    return id;
}

bool DaemonApp::isFirstBoot()
{
    const int cached=fllm_manager_policy_boot(m_policy.get());
    if(cached>=0)return cached;

    QDBusMessage msg = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"),
                                                      QStringLiteral("/org/freedesktop/systemd1"),
                                                      QStringLiteral("org.freedesktop.DBus.Properties"),
                                                      QStringLiteral("Get"));

    msg << QStringLiteral("org.freedesktop.systemd1.Manager") << QStringLiteral("SoftRebootsCount");

    const QDBusMessage reply = QDBusConnection::systemBus().call(msg);

    bool valid=false;
    quint64 count=0;
    if(reply.type()==QDBusMessage::ReplyMessage&&reply.arguments().size()==1
        &&reply.arguments().first().metaType()==QMetaType::fromType<QDBusVariant>()) {
        count=qvariant_cast<QDBusVariant>(reply.arguments().first()).variant().toULongLong(&valid);
    }
    if(!valid)qWarning()<<"Could not read SoftRebootsCount:"<<reply.errorName()<<reply.errorMessage();
    return fllm_manager_policy_observe_boot(m_policy.get(),valid,count);
};
}

int main(int argc, char **argv)
{
    // create application
    PLASMALOGIN::DaemonApp app(argc, argv);

    // run application
    return app.exec();
}

#include "moc_DaemonApp.cpp"
