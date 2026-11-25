// Modified by FluffNet LLC, 2026-11-16.
// Modified by FluffNet LLC, 2026-10-30.
/***************************************************************************
 * SPDX-FileCopyrightText: 2015 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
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

#include "GreeterProxy.h"
#include "SocketWriter.h"
#include "GreeterWire.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>

namespace PLASMALOGIN
{
class GreeterProxyPrivate
{
public:
    bool lockoutSupported = false;
    SessionModel *sessionModel{nullptr};
    QLocalSocket *socket{nullptr};
    GreeterWire *wire{nullptr};
};

GreeterProxy::GreeterProxy(QObject *parent)
    : QObject(parent)
    , d(new GreeterProxyPrivate())
{
    d->socket = new QLocalSocket(this);
    d->wire = new GreeterWire(d->socket,true);
    // connect signals
    connect(d->socket, &QLocalSocket::connected, this, &GreeterProxy::connected);
    connect(d->socket, &QLocalSocket::disconnected, this, &GreeterProxy::disconnected);
    connect(d->socket, &QLocalSocket::readyRead, this, &GreeterProxy::readyRead);
    connect(d->socket, &QLocalSocket::errorOccurred, this, &GreeterProxy::error);

    const QString socket = qEnvironmentVariable("SDDM_SOCKET");
    qDebug() << "TRYING SOCKET" << socket;
    // connect to server
    d->socket->connectToServer(socket);
}

GreeterProxy::~GreeterProxy()
{
    d->socket->disconnect(this);
    delete d;
}
bool GreeterProxy::isConnected() const
{
    return d->socket->state() == QLocalSocket::ConnectedState;
}

void GreeterProxy::setSessionModel(SessionModel *model)
{
    d->sessionModel = model;
}

void GreeterProxy::login(const QString &user, const QString &password, const PLASMALOGIN::SessionType sessionType, const QString &sessionFileName) const
{
    SocketWriter(d->socket) << quint32(GreeterMessages::Login) << user << password << static_cast<uint32_t>(sessionType) << sessionFileName;
}

void GreeterProxy::requestLockout(quint32 serial, const QString &username)
{
    if (!d->lockoutSupported) return;
    SocketWriter(d->socket) << quint32(GreeterMessages::Lockout) << serial << username;
}

void GreeterProxy::requestKeyboardConfig(quint32 serial, const QString &username)
{
    SocketWriter(d->socket) << quint32(GreeterMessages::KeyboardConfig) << serial << username;
}

void GreeterProxy::dismissFailure()
{
    SocketWriter(d->socket) << quint32(GreeterMessages::FailureDetails) << m_failureDetails;
    m_failureDetails.clear();
    Q_EMIT failureDetailsChanged();
}

void GreeterProxy::connected()
{
    // log connection
    qDebug() << "Connected to the daemon.";

    // send connected message
    SocketWriter(d->socket) << quint32(GreeterMessages::Connect);
    emit daemonConnected();
}

void GreeterProxy::disconnected()
{
    d->lockoutSupported = false;
    // log disconnection
    qDebug() << "Disconnected from the daemon.";

    Q_EMIT socketDisconnected();
}

void GreeterProxy::error()
{
    qCritical() << "Socket error: " << d->socket->errorString();
    m_failureDetails = QStringLiteral("Login-manager connection error: %1").arg(d->socket->errorString());
    Q_EMIT failureDetailsChanged();
}

void GreeterProxy::readyRead()
{
    QPointer<GreeterProxy> self(this);
    QPointer<QLocalSocket> original(d->socket);
    QPointer<GreeterWire> channel(d->wire);
    while(self&&original&&channel) {
        const int next=channel->next();
        if(!next)return;
        if(next<0) {
            original->abort();
            if(!self)return;
            m_failureDetails=QStringLiteral("Login-manager connection returned a malformed or oversized message.");
            Q_EMIT failureDetailsChanged();
            return;
        }
        switch(DaemonMessages(next-1)) {
        case DaemonMessages::LoginSucceeded: Q_EMIT loginSucceeded();break;
        case DaemonMessages::LoginFailed: Q_EMIT loginFailed();break;
        case DaemonMessages::FailureDetails:
            m_failureDetails=channel->text(0);Q_EMIT failureDetailsChanged();break;
        case DaemonMessages::InformationMessage: Q_EMIT informationMessage(channel->text(0));break;
        case DaemonMessages::Lockout: Q_EMIT lockoutReceived(quint32(channel->number(0)),channel->number(1));break;
        case DaemonMessages::KeyboardConfig: {
            const auto settings=channel->text(0);
            d->lockoutSupported=QJsonDocument::fromJson(settings.toUtf8()).object().value(QStringLiteral("LockoutSupported")).toBool();
            Q_EMIT keyboardConfigReceived(quint32(channel->number(0)),settings);
            break;
        }
        }
    }
}
}

#include "moc_GreeterProxy.cpp"
