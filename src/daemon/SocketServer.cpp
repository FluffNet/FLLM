// Modified by FluffNet LLC, 2026-11-16.
#include "LoginFailure.h"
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

#include "SocketServer.h"

#include "Messages.h"
#include "SocketWriter.h"
#include "GreeterWire.h"
#include "Utils.h"
#include "UserKeyboardConfig.h"
#include "UserLockout.h"
#include <QJsonDocument>

#include <QDebug>
#include <QLocalServer>
#include <QLocalSocket>

namespace PLASMALOGIN
{
SocketServer::SocketServer(QObject *parent)
    : QObject(parent)
{
}

QString SocketServer::socketAddress() const
{
    if (m_server) {
        return m_server->fullServerName();
    }
    return QString();
}

bool SocketServer::start(const QString &displayName)
{
    // check if the server has been created already
    if (m_server) {
        return false;
    }

    QString socketName = QStringLiteral("plasmalogin-%1-%2").arg(displayName).arg(generateName(6));

    // log message
    qDebug() << "Socket server starting...";

    // create server
    m_server = new QLocalServer(this);

    // set server options
    m_server->setSocketOptions(QLocalServer::UserAccessOption);

    // start listening
    if (!m_server->listen(socketName)) {
        // log message
        qCritical() << "Failed to start socket server.";
        LoginFailure::call(2, failureSeat, QStringLiteral("Login-manager socket could not be opened: %1").arg(m_server->errorString()));

        // return fail
        return false;
    }

    // log message
    qDebug() << "Socket server started.";

    // connect signals
    connect(m_server, &QLocalServer::newConnection, this, &SocketServer::newConnection);

    // return success
    return true;
}

void SocketServer::stop()
{
    // check flag
    if (!m_server) {
        return;
    }

    // log message
    qDebug() << "Socket server stopping...";

    // Retire accepted transports before any queued readyRead can start work.
    auto *original = m_server;
    m_server = nullptr;
    original->disconnect(this);
    original->close();
    for (auto *socket : original->findChildren<QLocalSocket *>()) {
        socket->disconnect(this);
        socket->abort();
    }
    original->deleteLater();

    // log message
    qDebug() << "Socket server stopped.";
}

void SocketServer::newConnection()
{
    if (!m_server || sender()!=m_server) return;
    QPointer<SocketServer> self(this);
    QPointer<QLocalServer> server(m_server);
    while (self&&server&&m_server==server&&server->hasPendingConnections()) {
        auto *socket=m_server->nextPendingConnection();
        if(!socket)break;
        auto *wire=new GreeterWire(socket,false);
        connect(socket,&QLocalSocket::readyRead,this,[this,socket,wire] { readSocket(socket,wire); });
        connect(socket,&QLocalSocket::disconnected,socket,&QLocalSocket::deleteLater);
        if(socket->bytesAvailable())readSocket(socket,wire);
        // Recheck guarded original objects before draining the next arrival.
    }
}

void SocketServer::readSocket(QLocalSocket *socket,GreeterWire *wire)
{
    QPointer<SocketServer> self(this);
    QPointer<QLocalSocket> original(socket);
    QPointer<GreeterWire> channel(wire);
    while(self&&original&&channel) {
        const int next=channel->next();
        if(!next)return;
        if(next<0){qWarning()<<"Malformed or oversized greeter message";original->abort();return;}
        switch(GreeterMessages(next-1)) {
        case GreeterMessages::Connect:
            Q_EMIT connected();
            if(!self||!original)return;
            SocketWriter(original) << quint32(DaemonMessages::FailureDetails) << LoginFailure::call(4,failureSeat);
            break;
        case GreeterMessages::FailureDetails:
            LoginFailure::call(5,failureSeat,channel->text(0));
            publishFailure();
            break;
        case GreeterMessages::Login: {
            const QString user=channel->text(0);
            QString password=channel->text(1);
            const Session session=Session::create(Session::Type(channel->number(1)),channel->text(2));
            Q_EMIT login(original,user,password,session);
            password.fill(QChar(0));
            break;
        }
        case GreeterMessages::Lockout:
            SocketWriter(original) << quint32(DaemonMessages::Lockout) << quint32(channel->number(0)) << FllmLockout::readUser(channel->text(0));
            break;
        case GreeterMessages::KeyboardConfig: {
            const quint32 serial=quint32(channel->number(0));
            auto settings=FllmKeyboard::readUser(channel->text(0));
            settings.insert(QStringLiteral("LockoutSupported"),true);
            SocketWriter(original) << quint32(DaemonMessages::KeyboardConfig) << serial
                << QString::fromUtf8(QJsonDocument(settings).toJson(QJsonDocument::Compact));
            break;
        }
        }
    }
}

void SocketServer::publishFailure()
{
    const auto details = LoginFailure::call(4, failureSeat);
    const auto sockets = m_server ? m_server->findChildren<QLocalSocket *>() : QList<QLocalSocket *>();
    for (auto *socket : sockets) {
        if (socket->state() == QLocalSocket::ConnectedState)
            SocketWriter(socket) << quint32(DaemonMessages::FailureDetails) << details;
    }
}

void SocketServer::loginFailed(QLocalSocket *socket)
{
    SocketWriter(socket) << quint32(DaemonMessages::LoginFailed);
}

void SocketServer::loginSucceeded(QLocalSocket *socket)
{
    SocketWriter(socket) << quint32(DaemonMessages::LoginSucceeded);
}

void SocketServer::informationMessage(QLocalSocket *socket, const QString &message)
{
    SocketWriter(socket) << quint32(DaemonMessages::InformationMessage) << message;
}
}

#include "moc_SocketServer.cpp"
