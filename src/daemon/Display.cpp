extern "C" int fllm_reuse_cleanup(bool selected, bool activated);
// Modified by FluffNet LLC, 2026-11-16.
#include "LoginFailure.h"
// Modified by FluffNet LLC, 2026-10-29.
/***************************************************************************
 * SPDX-FileCopyrightText: 2014-2015 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
 * SPDX-FileCopyrightText: 2014 Martin Bříza <mbriza@redhat.com>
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

#include "Display.h"

#include "DaemonApp.h"
#include "DisplayManager.h"
#include "Fingerprint.h"
#include "Greeter.h"
#include "MainConfigLoader.h"
#include "Seat.h"
#include "SocketServer.h"

#include <QDebug>
#include <QFile>
#include <QLocalSocket>
#include <QTimer>

#include <pwd.h>
#include <sys/time.h>
#include <unistd.h>

#include <fcntl.h>
#include <sys/ioctl.h>

#include "VirtualTerminal.h"
#include "config.h"

static int s_ttyFailures = 0;

namespace PLASMALOGIN
{
Display::Display(Seat *parent)
    : QObject(parent)
    , m_auth(new Auth(this))
    , m_seat(parent)
    , m_socketServer(new SocketServer(this))
    , m_greeter(new Greeter(this))
{
    if (seat()->canTTY()) {
        m_terminalId = seat()->availableVt();
    }
    qDebug("Using VT %d", m_terminalId.tty());

    m_socketServer->failureSeat = seat()->name();

    connectAuth();
    if (m_terminalId.isValid() && seat()->name() == QLatin1String("seat0")) {
        m_fingerprint = new Fingerprint(seat()->name(), m_terminalId.tty(), this);
        connect(m_socketServer, &SocketServer::fingerprintSelection, this, [this](QLocalSocket *socket, quint32 serial, const QString &user) {
            if (!m_loginCommitted) m_fingerprint->select(socket, serial, user);
        });
        connect(m_socketServer, &SocketServer::fingerprintCommit, m_fingerprint, &Fingerprint::commit);
        connect(m_fingerprint, &Fingerprint::authenticated, this, &Display::finishFingerprint);
    }

    // connect login signal
    connect(m_socketServer, &SocketServer::login, this, &Display::login);

    // connect login result signals
    connect(this, &Display::loginFailed, m_socketServer, &SocketServer::loginFailed);
    connect(this, &Display::loginSucceeded, m_socketServer, &SocketServer::loginSucceeded);

    connect(m_greeter, &Greeter::failed, this, &Display::stop);
    connect(m_greeter, &Greeter::ttyFailed, this, [this] {
        ++s_ttyFailures;
        if (s_ttyFailures > 5) {
            QCoreApplication::exit(23);
        }
        // It might be the case that we are trying a tty that has been taken over by a
        // different process. In such a case, switch back to the initial one and try again.
        VirtualTerminal::jumpToVt(PLASMALOGIN_INITIAL_VT, true);
        stop();
    });
}

void Display::connectAuth()
{
    // respond to authentication requests
    m_auth->setVerbose(true);
    connect(m_auth, &Auth::requestChanged, this, &Display::slotRequestChanged);
    connect(m_auth, &Auth::authentication, this, &Display::slotAuthenticationFinished);
    connect(m_auth, &Auth::sessionStarted, this, &Display::slotSessionStarted);
    connect(m_auth, &Auth::finished, this, &Display::slotHelperFinished);
    connect(m_auth, &Auth::info, this, &Display::slotAuthInfo);
    connect(m_auth, &Auth::error, this, &Display::slotAuthError);
}

Display::~Display()
{
    disconnect(m_auth, &Auth::finished, this, &Display::slotHelperFinished);
    stop();
}

int Display::terminalId() const
{
    return (m_auth->isActive() ? m_sessionTerminalId : m_terminalId).tty();
}

QString Display::sessionType() const
{
    return "wayland";
}

Seat *Display::seat() const
{
    return m_seat;
}

void Display::setAutoLogin(const QString &user, const QString &session)
{
    m_autologinUser = user;
    m_autologinSession = Session();
    if (user.isEmpty()) {
        return;
    }

    m_autologinSession = Session::create(Session::WaylandSession, session);
    if (!m_autologinSession.isValid()) {
        m_autologinSession = Session::create(Session::X11Session, session);
    }
    if (!m_autologinSession.isValid()) {
        if (LoginFailure::expectedMissingAutologin(user, session)) {
            qInfo() << "Ignoring leftover FluffSetup autologin configuration: setup session is absent; showing greeter";
            return;
        }
        LoginFailure::call(2, seat()->name(), QStringLiteral("The configured automatic-login session could not be found: %1").arg(session));
        qCritical() << "Unable to find autologin session entry" << session << "for user" << user << "on seat" << seat()->name()
                    << "— falling back to the greeter";
    }
}

bool Display::start()
{
    if (m_started) {
        return true;
    }

    m_started = true;

    // Handle autologin early, unless it needs the display server to be up
    // (rootful X + X11 autologin session).
    if (m_autologinSession.isValid()) {
        m_auth->setAutologin(true);
        if (startAuth(m_autologinUser, QString(), m_autologinSession)) {
            return true;
        } else {
            return handleAutologinFailure();
        }
    }

    // no reason for this to be queued, other than porting
    QMetaObject::invokeMethod(this, &Display::displayServerStarted, Qt::QueuedConnection);
    return true;
}

void Display::startSocketServerAndGreeter()
{
    // start socket server
    m_socketServer->start(QString());
    // change the owner and group of the socket to avoid permission denied errors
    struct passwd *pw = getpwnam("flufflinuxlogin");
    if (pw) {
        if (chown(qPrintable(m_socketServer->socketAddress()), pw->pw_uid, pw->pw_gid) == -1) {
            qWarning() << "Failed to change owner of the socket";
            return;
        }
    }

    m_greeter->setSocket(m_socketServer->socketAddress());

    // start greeter
    m_greeter->start();
}

bool Display::handleAutologinFailure()
{
    qWarning() << "Autologin failed!";
    m_auth->setAutologin(false);
    // For late autologin handling only the greeter needs to be started.

    QMetaObject::invokeMethod(this, &Display::displayServerStarted, Qt::QueuedConnection);
    return true;
}

void Display::displayServerStarted()
{
    // log message
    qDebug() << "Display server started.";

    startSocketServerAndGreeter();
}

void Display::stop()
{
    // check flag
    if (!m_started) {
        return;
    }

    if (m_fingerprint) m_fingerprint->stop();

    // stop the greeter
    m_greeter->stop();

    m_auth->stop();

    // stop socket server
    m_socketServer->stop();

    // reset flag
    m_started = false;

    // emit signal
    emit stopped();
}

void Display::login(QLocalSocket *socket, const QString &user, const QString &password, const Session &session)
{
    if (m_loginCommitted) return;
    m_socket = socket;

    // the PLASMALOGIN user has special privileges that skip password checking so that we can load the greeter
    // block ever trying to log in as the PLASMALOGIN user
    if (user == QLatin1String("flufflinuxlogin")) {
        LoginFailure::call(0, seat()->name());
        LoginFailure::call(2, seat()->name(), QStringLiteral("Interactive login to the greeter service account is not permitted."));
        m_socketServer->publishFailure();
        emit loginFailed(m_socket);
        return;
    }

    // authenticate
    startAuth(user, password, session);
}

bool Display::startAuth(const QString &user, const QString &password, const Session &session)
{
    qDebug() << "start auth" << "user" << session.isValid() << session.exec();

    if (m_auth->isActive()) {
        qWarning() << "Existing authentication ongoing, aborting";
        LoginFailure::call(2, seat()->name(), QStringLiteral("Another authentication or session is still in progress."));
        m_socketServer->publishFailure();
        emit loginFailed(m_socket);
        return false;
    }

    if (!prepareAuth(user, password, session)) return false;
    m_auth->start();
    return true;
}

bool Display::prepareAuth(const QString &user, const QString &password, const Session &session)
{
    m_passPhrase = password;
    LoginFailure::call(0, seat()->name(), password);

    // sanity check
    if (!session.isValid()) {
        qCritical() << "Invalid session" << session.fileName();
        LoginFailure::call(2, seat()->name(), QStringLiteral("Invalid session: %1").arg(session.fileName()));
        m_socketServer->publishFailure();
        emit loginFailed(m_socket);
        return false;
    }

    if (session.xdgSessionType().isEmpty()) {
        qCritical() << "Failed to find XDG session type for session" << session.fileName();
        LoginFailure::call(2, seat()->name(), QStringLiteral("Missing session type: %1").arg(session.fileName()));
        m_socketServer->publishFailure();
        emit loginFailed(m_socket);
        return false;
    }
    if (session.exec().isEmpty()) {
        qCritical() << "Failed to find command for session" << session.fileName();
        LoginFailure::call(2, seat()->name(), QStringLiteral("Missing session command: %1").arg(session.fileName()));
        m_socketServer->publishFailure();
        emit loginFailed(m_socket);
        return false;
    }

    m_reuseSessionId = QString();

    m_reuseActivated = false;
    QString reuseError;
    m_reuseSessionId = seat()->reusableSessionId(user, session.xdgSessionType(), &reuseError);
    if (!reuseError.isEmpty()) {
        LoginFailure::call(2, seat()->name(), reuseError);
        m_socketServer->publishFailure();
        emit loginFailed(m_socket);
        return false;
    }

    // save session desktop file name, we'll use it to set the
    // last session later, in slotAuthenticationFinished()
    m_sessionName = session.fileName();

    m_sessionTerminalId = {m_terminalId.tty(), m_terminalId.ttyFd().duplicate()};

    if (m_reuseSessionId.isEmpty() && m_greeter->isRunning()) {
        // Create a new VT when we need to have another compositor running
        if (seat()->canTTY()) {
            m_sessionTerminalId = VirtualTerminal::setUpNewVt();
        }
    }

    // some information
    qDebug() << "Session" << m_sessionName << "selected, command:" << session.exec() << "for VT" << m_sessionTerminalId.tty() << session.xdgSessionType();

    QProcessEnvironment env;
    env.insert(QStringLiteral("PATH"), PlasmaLogin::config()->defaultPath());
    env.insert(QStringLiteral("XDG_SEAT_PATH"), daemonApp->displayManager()->seatPath(seat()->name()));
    env.insert(QStringLiteral("XDG_SESSION_PATH"), daemonApp->displayManager()->sessionPath(QStringLiteral("Session%1").arg(daemonApp->newSessionId())));
    env.insert(QStringLiteral("DESKTOP_SESSION"), session.desktopSession());
    if (!session.desktopNames().isEmpty()) {
        env.insert(QStringLiteral("XDG_CURRENT_DESKTOP"), session.desktopNames());
    }
    env.insert(QStringLiteral("XDG_SESSION_CLASS"), QStringLiteral("user"));
    env.insert(QStringLiteral("XDG_SESSION_TYPE"), session.xdgSessionType());
    env.insert(QStringLiteral("XDG_SEAT"), seat()->name());
    if (m_sessionTerminalId.isValid()) {
        env.insert(QStringLiteral("XDG_VTNR"), QString::number(m_sessionTerminalId.tty()));
    }
    env.insert(QStringLiteral("XDG_SESSION_DESKTOP"), session.desktopNames());

    m_auth->setUser(user);
    m_auth->setSession(m_reuseSessionId.isEmpty() ? session.exec() : QString());
    m_auth->insertEnvironment(env);

    return true;
}

void Display::finishFingerprint(Auth *worker, QLocalSocket *socket, const QString &user, const Session &session)
{
    auto *password = m_auth;
    disconnect(password, nullptr, this, nullptr);
    if (password->isActive()) {
        connect(password, &Auth::finished, password, &QObject::deleteLater);
        password->cancel();
    } else {
        password->deleteLater();
    }

    m_auth = worker;
    worker->setParent(this);
    m_socket = socket;
    if (!prepareAuth(user, QString(), session)) {
        connect(worker, &Auth::finished, worker, &QObject::deleteLater);
        worker->cancel();
        m_auth = new Auth(this);
        connectAuth();
        return;
    }

    m_fingerprintWon = true;
    connectAuth();
    slotAuthenticationFinished(user, true);
    worker->authorizeFingerprint();
}

void Display::slotAuthenticationFinished(const QString &user, bool success)
{
    if (m_auth->autologin() && !success) {
        handleAutologinFailure();
        return;
    }

    if (success) {
        m_loginCommitted = true;
        if (m_fingerprint) m_fingerprint->stop();
        qDebug() << "Authentication for user " << user << " successful";

        if (!m_reuseSessionId.isNull()) {
            auto failure = seat()->revalidateReuse(user);
            if (failure.isEmpty()) failure = seat()->activateSession(m_reuseSessionId);
            if (!failure.isEmpty()) {
                LoginFailure::call(2, seat()->name(), failure);
                m_socketServer->publishFailure();
                emit loginFailed(m_socket);
                m_socket = nullptr;
                return;
            }
            m_reuseActivated = true;
            qInfo() << "Authenticated reuse of existing desktop" << m_reuseSessionId;
        }

        if (m_socket) {
            emit loginSucceeded(m_socket);
        }
    } else if (m_socket) {
        qDebug() << "Authentication for user " << user << " failed";
        emit loginFailed(m_socket);
    }
    m_socket = nullptr;
}

void Display::slotAuthInfo(const QString &message, Auth::Info info)
{
    qWarning() << "Authentication information:" << info << message;

    if (!m_socket) {
        return;
    }

    m_socketServer->informationMessage(m_socket, message);
}

void Display::slotAuthError(const QString &message, Auth::Error error)
{
    qWarning() << "Authentication error:" << error << message;
    // PAM authentication feedback already has an inline path in the greeter.
    if (error != Auth::ERROR_AUTHENTICATION) {
        LoginFailure::call(2, seat()->name(), QStringLiteral("Authentication/helper error %1: %2").arg(int(error)).arg(message));
        m_socketServer->publishFailure();
    }

    if (!m_socket) {
        return;
    }

    m_socketServer->informationMessage(m_socket, message);
    if (error == Auth::ERROR_AUTHENTICATION) {
        emit loginFailed(m_socket);
    }
}

void Display::slotHelperFinished(Auth::HelperExitStatus status)
{
    // An authentication rejection ends the attempt and clears the report's
    // secret. Keep any existing internal error report, but don't create one
    // from the routine authentication exit code alone.
    LoginFailure::call(3, seat()->name(), {}, status == Auth::HELPER_AUTH_ERROR ? 0 : int(status));
    m_socketServer->publishFailure();
    // Don't restart greeter and display server unless plasmalogin-helper exited
    // with an internal error or the user session finished successfully,
    // we want to avoid greeter from restarting when an authentication
    // error happens (in this case we want to show the message from the
    // greeter
    const auto cleanup = fllm_reuse_cleanup(!m_reuseSessionId.isEmpty(), m_reuseActivated);
    if (cleanup == 1) {
        stop();
    } else if (cleanup == 0) {
        // An authentication-only reuse attempt never starts a new desktop.
        // Keep the current greeter on failed authentication/revalidation.
        m_reuseSessionId.clear();
        m_loginCommitted = false;
        if (m_fingerprintWon) {
            m_auth->deleteLater();
            m_auth = new Auth(this);
            m_fingerprintWon = false;
            connectAuth();
        }
    } else if (status != Auth::HELPER_AUTH_ERROR) {
        stop();
    }
}

void Display::slotRequestChanged()
{
    if (m_auth->request()->prompts().length() == 1) {
        m_auth->request()->prompts()[0]->setResponse(qPrintable(m_passPhrase));
        m_auth->request()->done();
    } else if (m_auth->request()->prompts().length() == 2) {
        m_auth->request()->prompts()[0]->setResponse(qPrintable(m_auth->user()));
        m_auth->request()->prompts()[1]->setResponse(qPrintable(m_passPhrase));
        m_auth->request()->done();
    }
}

void Display::slotSessionStarted(bool success)
{
    qDebug() << "Session started" << success;
    if (!success) {
        LoginFailure::call(2, seat()->name(), QStringLiteral("The session process could not be started. No additional startup error was supplied."));
        m_socketServer->publishFailure();
    }
    if (success) {
        QTimer::singleShot(5000, m_greeter, &Greeter::stop);
    }
}
}

#include "moc_Display.cpp"
