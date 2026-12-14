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

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QTimer>

namespace PLASMALOGIN
{
class GreeterProxyPrivate
{
public:
    bool lockoutSupported = false;
    bool fingerprintSupported = false;
    bool fingerprintPending = false;
    quint32 fingerprintSerial = 0;
    QString fingerprintUser;
    SessionModel *sessionModel{nullptr};
    QLocalSocket *socket{nullptr};
    QTimer *connectionStatusTimer{nullptr};
};

GreeterProxy::GreeterProxy(QObject *parent)
    : QObject(parent)
    , d(new GreeterProxyPrivate())
{
    d->socket = new QLocalSocket(this);
    d->connectionStatusTimer = new QTimer(this);
    d->connectionStatusTimer->setInterval(3000);
    connect(d->connectionStatusTimer, &QTimer::timeout, this, [this] {
        SocketWriter(d->socket) << quint32(GreeterMessages::ConnectionStatuses);
    });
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

void GreeterProxy::selectFingerprintUser(const QString &user)
{
    if (d->fingerprintUser == user) return;
    d->fingerprintUser = user;
    d->fingerprintPending = false;
    ++d->fingerprintSerial;
    if (m_fingerprintAvailable) {
        m_fingerprintAvailable = false;
        Q_EMIT fingerprintStatusChanged();
    }
    if (d->fingerprintSupported)
        SocketWriter(d->socket) << quint32(GreeterMessages::FingerprintSelection) << d->fingerprintSerial << user;
}

void GreeterProxy::confirmFingerprint(const QString &user, PLASMALOGIN::SessionType sessionType, const QString &sessionFileName)
{
    if (!d->fingerprintPending || user.isEmpty() || user != d->fingerprintUser) return;
    d->fingerprintPending = false;
    SocketWriter(d->socket) << quint32(GreeterMessages::FingerprintCommit) << d->fingerprintSerial
                           << static_cast<quint32>(sessionType) << sessionFileName;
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
    d->fingerprintSupported = false;
    d->fingerprintPending = false;
    if (m_fingerprintAvailable) {
        m_fingerprintAvailable = false;
        Q_EMIT fingerprintStatusChanged();
    }
    d->connectionStatusTimer->stop();
    if (!m_connectionStatuses.isEmpty()) {
        m_connectionStatuses.clear();
        Q_EMIT connectionStatusesChanged();
    }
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
    // input stream
    QDataStream input(d->socket);

    while (input.device()->bytesAvailable()) {
        // read message
        quint32 message;
        input.startTransaction();
        input >> message;

        switch (DaemonMessages(message)) {
        case DaemonMessages::LoginSucceeded: {
            if (!input.commitTransaction()) return;
            // log message
            qDebug() << "Message received from daemon: LoginSucceeded";

            // emit signal
            emit loginSucceeded();
        } break;
        case DaemonMessages::FailureDetails: {
            QString details;
            input >> details;
            if (!input.commitTransaction()) return;
            m_failureDetails = details;
            Q_EMIT failureDetailsChanged();
        } break;
        case DaemonMessages::LoginFailed: {
            if (!input.commitTransaction()) return;
            // log message
            qDebug() << "Message received from daemon: LoginFailed";

            // emit signal
            emit loginFailed();
        } break;
        case DaemonMessages::InformationMessage: {
            QString message;
            input >> message;
            if (!input.commitTransaction()) return;

            qDebug() << "Information Message received from daemon: " << message;
            emit informationMessage(message);
        } break;
        case DaemonMessages::ConnectionStatuses: {
            QVariantMap statuses;
            input >> statuses;
            if (!input.commitTransaction()) return;
            if (m_connectionStatuses != statuses) {
                m_connectionStatuses = std::move(statuses);
                Q_EMIT connectionStatusesChanged();
            }
        } break;
        case DaemonMessages::Lockout: {
            quint32 serial; qint64 remaining;
            input >> serial >> remaining;
            if (!input.commitTransaction()) return;
            emit lockoutReceived(serial, remaining);
        } break;
        case DaemonMessages::FingerprintStatus: {
            quint32 serial;
            quint32 value;
            input >> serial >> value;
            if (!input.commitTransaction()) return;
            if (serial != d->fingerprintSerial) break;
            const auto status = FingerprintStatus(value);
            const bool available = status == FingerprintStatus::Ready || status == FingerprintStatus::Retry;
            if (available != m_fingerprintAvailable) {
                m_fingerprintAvailable = available;
                Q_EMIT fingerprintStatusChanged();
            }
            if (status == FingerprintStatus::Retry) Q_EMIT fingerprintRetry();
            if (status == FingerprintStatus::Match) {
                d->fingerprintPending = true;
                Q_EMIT fingerprintMatched(d->fingerprintUser);
            } else {
                d->fingerprintPending = false;
            }
        } break;
        case DaemonMessages::KeyboardConfig: {
            quint32 serial; QString settings;
            input >> serial >> settings;
            if (!input.commitTransaction()) return;
            const auto capabilities = QJsonDocument::fromJson(settings.toUtf8()).object();
            d->lockoutSupported = capabilities.value(QStringLiteral("LockoutSupported")).toBool();
            if (capabilities.value(QStringLiteral("ConnectionStatusesSupported")).toBool()
                && !d->connectionStatusTimer->isActive()) {
                d->connectionStatusTimer->start();
                SocketWriter(d->socket) << quint32(GreeterMessages::ConnectionStatuses);
            }
            if (!d->fingerprintSupported && capabilities.value(QStringLiteral("FingerprintSupported")).toBool()) {
                d->fingerprintSupported = true;
                SocketWriter(d->socket) << quint32(GreeterMessages::FingerprintSelection)
                                       << d->fingerprintSerial << d->fingerprintUser;
            }
            emit keyboardConfigReceived(serial, settings);
        } break;
        default: {
            input.commitTransaction();
            // log message
            qWarning() << "Unknown message received from daemon.";
        }
        }
    }
}
}

#include "moc_GreeterProxy.cpp"
