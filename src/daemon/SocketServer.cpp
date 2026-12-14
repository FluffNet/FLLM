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
#include "Utils.h"
#include "UserKeyboardConfig.h"
#include "UserLockout.h"
#include <QJsonDocument>
#include <QVariantMap>

extern "C" void fllm_connection_statuses(void *context, void (*add)(void *, uint, bool));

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

    // delete server
    m_server->deleteLater();
    m_server = nullptr;

    // log message
    qDebug() << "Socket server stopped.";
}

void SocketServer::newConnection()
{
    // get pending connection
    QLocalSocket *socket = m_server->nextPendingConnection();

    // connect signals
    connect(socket, &QLocalSocket::readyRead, this, &SocketServer::readyRead);
    connect(socket, &QLocalSocket::disconnected, socket, &QLocalSocket::deleteLater);
}

void SocketServer::readyRead()
{
    QLocalSocket *socket = qobject_cast<QLocalSocket *>(sender());

    // check socket
    if (!socket) {
        return;
    }

    // input stream
    QDataStream input(socket);

    // Qt's QLocalSocket::readyRead is not designed to be called at every socket.write(),
    // so we need to use a loop to read all the signals.
    while (socket->bytesAvailable()) {
        // read message
        quint32 message;
        input.startTransaction();
        input >> message;

        switch (GreeterMessages(message)) {
        case GreeterMessages::Connect: {
            if (!input.commitTransaction()) return;
            // log message
            qDebug() << "Message received from greeter: Connect";

            // emit signal
            emit connected();
            SocketWriter(socket) << quint32(DaemonMessages::FailureDetails) << LoginFailure::call(4, failureSeat);
        } break;
        case GreeterMessages::FailureDetails: {
            QString acknowledged;
            input >> acknowledged;
            if (!input.commitTransaction()) return;
            LoginFailure::call(5, failureSeat, acknowledged);
            publishFailure();
        } break;
        case GreeterMessages::Login: {
            // log message
            qDebug() << "Message received from greeter: Login";

            // read username, pasword etc.
            QString user, password, filename;
            Session session;
            input >> user >> password >> session;
            if (!input.commitTransaction()) return;

            // emit signal
            emit login(socket, user, password, session);
        } break;
        case GreeterMessages::ConnectionStatuses: {
            if (!input.commitTransaction()) return;
            QVariantMap statuses;
            fllm_connection_statuses(&statuses, [](void *context, uint uid, bool remote) {
                static_cast<QVariantMap *>(context)->insert(QString::number(uid), remote ? 2 : 1);
            });
            SocketWriter(socket) << quint32(DaemonMessages::ConnectionStatuses) << statuses;
        } break;
        case GreeterMessages::FingerprintSelection: {
            quint32 serial;
            QString user;
            input >> serial >> user;
            if (!input.commitTransaction()) return;
            emit fingerprintSelection(socket, serial, user);
        } break;
        case GreeterMessages::FingerprintCommit: {
            quint32 serial;
            Session session;
            input >> serial >> session;
            if (!input.commitTransaction()) return;
            emit fingerprintCommit(socket, serial, session);
        } break;
        case GreeterMessages::Lockout: {
            quint32 serial; QString username;
            input >> serial >> username;
            if (!input.commitTransaction()) return;
            SocketWriter(socket) << quint32(DaemonMessages::Lockout) << serial << FllmLockout::readUser(username);
        } break;
        case GreeterMessages::KeyboardConfig: {
            quint32 serial; QString username;
            input >> serial >> username;
            if (!input.commitTransaction()) return;
            auto settings = FllmKeyboard::readUser(username);
            settings.insert(QStringLiteral("LockoutSupported"), true);
            settings.insert(QStringLiteral("ConnectionStatusesSupported"), true);
            settings.insert(QStringLiteral("FingerprintSupported"), true);
            SocketWriter(socket) << quint32(DaemonMessages::KeyboardConfig) << serial
                                 << QString::fromUtf8(QJsonDocument(settings).toJson(QJsonDocument::Compact));
        } break;
        default: {
            input.commitTransaction();
            // log message
            qWarning() << "Unknown message" << message;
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
