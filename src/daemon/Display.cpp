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

    // respond to authentication requests
    m_auth->setVerbose(true);
    connect(m_auth, &Auth::requestChanged, this, &Display::slotRequestChanged);
    connect(m_auth, &Auth::authentication, this, &Display::slotAuthenticationFinished);
    connect(m_auth, &Auth::sessionStarted, this, &Display::slotSessionStarted);
    connect(m_auth, &Auth::finished, this, &Display::slotHelperFinished);
    connect(m_auth, &Auth::info, this, &Display::slotAuthInfo);
    connect(m_auth, &Auth::error, this, &Display::slotAuthError);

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

Display::~Display()
{
    // Deliberate destruction cannot request a replacement display. Stop child
    // callbacks before their synchronous teardown and keep Rust state alive until
    // all original QObject children have gone.
    disconnect(this, nullptr, nullptr, nullptr);
    for (auto child : children()) child->disconnect(this);
    stop();
    while (!children().isEmpty()) delete children().first();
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
    setStateText(3,user);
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
                    << "- falling back to the greeter";
    }
}

bool Display::start()
{
    if (fllm_display_value(m_state.get(),0)) {
        return true;
    }

    if (!fllm_display_begin(m_state.get())) return false;

    // Handle autologin early, unless it needs the display server to be up
    // (rootful X + X11 autologin session).
    if (m_autologinSession.isValid()) {
        QPointer<Display> original(this);
        m_auth->setAutologin(true);
        if (!original) return false;
        if (startAuth(stateText(3), QString(), m_autologinSession)) return true;
        return original && handleAutologinFailure();
    }

    // no reason for this to be queued, other than porting
    queueGreeterStart();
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
    QPointer<Display> original(this);
    m_auth->setAutologin(false);
    if (!original) return false;
    // For late autologin handling only the greeter needs to be started.

    queueGreeterStart();
    return true;
}

void Display::queueGreeterStart()
{
    const auto generation=fllm_display_queue(m_state.get());
    if (!generation) return;
    QMetaObject::invokeMethod(this,[this,generation] {
        if (fllm_display_take_queue(m_state.get(),generation)) startSocketServerAndGreeter();
    },Qt::QueuedConnection);
}

void Display::stop()
{
    // check flag
    if (!fllm_display_stop(m_state.get())) {
        return;
    }

    QPointer<Display> original(this);
    // Retired above, before either synchronous child stop can emit callbacks.
    m_greeter->stop();
    if (!original) return;
    m_auth->stop();
    if (!original) return;

    // stop socket server
    m_socketServer->stop();

    // emit signal
    emit stopped();
}

void Display::login(QLocalSocket *socket, const QString &user, const QString &password, const Session &session)
{
    if (fllm_display_value(m_state.get(),4) || m_auth->isActive()) {
        // A second client cannot replace the original attempt's response socket.
        LoginFailure::call(2,seat()->name(),QStringLiteral("Another authentication or session is still in progress."));
        m_socketServer->publishFailure();
        emit loginFailed(socket);
        return;
    }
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
    qDebug() << "start auth" << "valid session" << session.isValid();

    const QString filename=session.isValid()?session.fileName():QString();
    const QString command=session.isValid()?session.exec():QString();
    const auto validation=fllm_display_prepare(m_state.get(),m_auth->isActive(),session.isValid(),!session.xdgSessionType().isEmpty(),!command.isEmpty());
    if (validation!=1) LoginFailure::call(0,seat()->name(),password);
    if (validation) {
        QString failure;
        switch(validation) {
        case 1: failure=QStringLiteral("Another authentication or session is still in progress."); break;
        case 2: failure=QStringLiteral("Invalid session: %1").arg(filename); break;
        case 3: failure=QStringLiteral("Missing session type: %1").arg(filename); break;
        default: failure=QStringLiteral("Missing session command: %1").arg(filename); break;
        }
        LoginFailure::call(2,seat()->name(),failure);
        m_socketServer->publishFailure();
        emit loginFailed(m_socket);
        return false;
    }
    const auto attempt=fllm_display_value(m_state.get(),2);
    setStateText(0,password);
    QPointer<Display> original(this);
    QString reuseError,reusePin;
    const auto reuse=seat()->reusableSessionId(user,session.xdgSessionType(),&reuseError,&reusePin);
    if (!original || !fllm_display_current(m_state.get(),attempt)) return false;
    if (!reuse.isEmpty() && reusePin.isEmpty()) reuseError=QStringLiteral("Could not verify the existing session properties.");
    if (!reuseError.isEmpty()) {
        fllm_display_prepared(m_state.get(),attempt,false);
        LoginFailure::call(2,seat()->name(),reuseError);
        m_socketServer->publishFailure();
        emit loginFailed(m_socket);
        return false;
    }
    setStateText(2,reuse);
    setStateText(4,reusePin);
    setStateText(5,session.xdgSessionType());
    setStateText(1,filename);

    m_sessionTerminalId = {m_terminalId.tty(), m_terminalId.ttyFd().duplicate()};

    if (stateText(2).isEmpty() && m_greeter->isRunning()) {
        // Create a new VT when we need to have another compositor running
        if (seat()->canTTY()) {
            m_sessionTerminalId = VirtualTerminal::setUpNewVt();
        }
    }

    // some information
    qDebug() << "Session" << stateText(1) << "selected, command:" << session.exec() << "for VT" << m_sessionTerminalId.tty() << session.xdgSessionType();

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

    if (!fllm_display_prepared(m_state.get(),attempt,true)) return false;
    m_auth->setUser(user);
    if (!original || !fllm_display_current(m_state.get(),attempt)) return false;
    m_auth->setSession(stateText(2).isEmpty() ? session.exec() : QString());
    if (!original || !fllm_display_current(m_state.get(),attempt)) return false;
    m_auth->insertEnvironment(env);
    m_auth->start();

    return true;
}

void Display::slotAuthenticationFinished(const QString &user, bool success)
{
    const auto attempt=fllm_display_authenticated(m_state.get(),success);
    if (!attempt) return;
    QPointer<Display> original(this);
    if (m_auth->autologin() && !success) {
        handleAutologinFailure();
        return;
    }

    if (success) {
        qDebug() << "Authentication for user " << user << " successful";

        if (!stateText(2).isEmpty()) {
            auto failure = seat()->revalidateReuse(user,stateText(5),stateText(4));
            if (!original || !fllm_display_current(m_state.get(),attempt)) return;
            if (failure.isEmpty()) failure = seat()->activateSession(stateText(2));
            if (!original || !fllm_display_current(m_state.get(),attempt)) return;
            if (!failure.isEmpty()) {
                LoginFailure::call(2, seat()->name(), failure);
                m_socketServer->publishFailure();
                const auto socket=m_socket;
                m_socket=nullptr;
                emit loginFailed(socket);
                return;
            }
            if (!fllm_display_activated(m_state.get(),attempt)) return;
            qInfo() << "Authenticated reuse of existing desktop" << stateText(2);
        }

        const auto socket=m_socket;
        m_socket=nullptr;
        if (socket) emit loginSucceeded(socket);
    } else {
        const auto socket=m_socket;
        m_socket=nullptr;
        qDebug() << "Authentication for user " << user << " failed";
        if (socket) emit loginFailed(socket);
    }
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
    LoginFailure::call(2, seat()->name(), QStringLiteral("Authentication/helper error %1: %2").arg(int(error)).arg(message));
    m_socketServer->publishFailure();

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
    LoginFailure::call(3, seat()->name(), {}, int(status));
    m_socketServer->publishFailure();
    // Don't restart greeter and display server unless plasmalogin-helper exited
    // with an internal error or the user session finished successfully,
    // we want to avoid greeter from restarting when an authentication
    // error happens (in this case we want to show the message from the
    // greeter
    if (fllm_display_helper_finished(m_state.get(),int(status))) stop();
}

void Display::slotRequestChanged()
{
    if (m_auth->request()->prompts().length() == 1) {
        m_auth->request()->prompts()[0]->setResponse(qPrintable(stateText(0)));
        m_auth->request()->done();
    } else if (m_auth->request()->prompts().length() == 2) {
        m_auth->request()->prompts()[0]->setResponse(qPrintable(m_auth->user()));
        m_auth->request()->prompts()[1]->setResponse(qPrintable(stateText(0)));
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
    const auto attempt=fllm_display_session_started(m_state.get(),success);
    if (attempt) {
        QTimer::singleShot(5000,this,[this,attempt] {
            if (fllm_display_cleanup_timer(m_state.get(),attempt)) m_greeter->stop();
        });
    }
}
}

#include "moc_Display.cpp"
