// Modified by FluffNet LLC, 2026-11-16.
#include "LoginFailure.h"
#include "Seat.h"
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

#include "Greeter.h"
#include "SessionEnvironment.h"

#include "Constants.h"
#include "DaemonApp.h"
#include "Display.h"
#include "DisplayManager.h"
#include "MainConfigLoader.h"
#include "Seat.h"

#include <QStandardPaths>
#include <QtCore/QDebug>
#include <QtCore/QProcess>
#include <VirtualTerminal.h>

namespace PLASMALOGIN
{
Greeter::Greeter(Display *parent)
    : QObject(parent)
    , m_display(parent)
{
}

Greeter::~Greeter()
{
    if (m_auth) disconnect(m_auth, nullptr, this, nullptr);
    stop();
}

void Greeter::setSocket(const QString &socket)
{
    m_socket = socket;
}

bool Greeter::start()
{
    const auto generation = fllm_greeter_process_begin(m_state.get());
    if (!generation) return false;
    m_generation = generation;

    QString greeterCommand = QStandardPaths::findExecutable(QStringLiteral("startplasma-login-wayland"));
    // allow overriding for test setups.
    greeterCommand = qEnvironmentVariable("PLASMALOGIN_GREETER_EXEC", greeterCommand);

    if (greeterCommand.isEmpty()) {
        qCritical("Could not find greeter");
        fllm_greeter_process_finished(m_state.get(), generation);
        return false;
    }

    Q_ASSERT(m_display);
    {
        // authentication
        m_auth = new Auth(this);
        m_auth->setVerbose(true);
        connect(m_auth, &Auth::requestChanged, this, &Greeter::onRequestChanged);
        connect(m_auth, &Auth::sessionStarted, this, &Greeter::onSessionStarted);
        connect(m_auth, &Auth::finished, this, &Greeter::onHelperFinished);
        connect(m_auth, &Auth::info, this, &Greeter::authInfo);
        connect(m_auth, &Auth::error, this, &Greeter::authError);

        const auto path=PlasmaLogin::config()->defaultPath();
        const auto seat=m_display->seat()->name();
        const auto seatPath=daemonApp->displayManager()->seatPath(seat);
        const auto sessionPath=daemonApp->displayManager()->sessionPath(QStringLiteral("Session%1").arg(daemonApp->newSessionId()));
        const auto kind=m_display->sessionType();
        const FllmGreeterLaunch configuration{rustText(path),rustText(seat),rustText(seatPath),rustText(sessionPath),rustText(kind),rustText(m_socket),m_display->terminalId()};
        SessionEnvironment env(QProcessEnvironment::systemEnvironment());
        fllm_greeter_launch_environment(env.state(),&configuration);
        m_auth->insertEnvironment(env.toQt());

        // log message
        qDebug() << "Greeter starting...";

        // start greeter
        m_auth->setUser(QStringLiteral("flufflinuxlogin"));
        m_auth->setGreeter(true);
        m_auth->setSession(greeterCommand);
        m_auth->start();
    }

    // return success
    return true;
}

void Greeter::stop()
{
    if (!fllm_greeter_process_stop(m_state.get())) return;
    qDebug() << "Greeter stopping...";
    if (m_auth) m_auth->stop();
}

void Greeter::onRequestChanged()
{
    if (sender() == m_auth && fllm_greeter_process_accepts(m_state.get(), m_generation))
        m_auth->request()->setFinishAutomatically(true);
}

void Greeter::onSessionStarted(bool success)
{
    if (sender() != m_auth || !fllm_greeter_process_accepts(m_state.get(), m_generation)) return;
    fllm_greeter_process_started(m_state.get(), m_generation, success);

    // log message
    if (success) {
        qDebug() << "Greeter session started successfully";
    } else {
        qDebug() << "Greeter session failed to start";
    }
}

void Greeter::onHelperFinished(Auth::HelperExitStatus status)
{
    if (sender() != m_auth || !fllm_greeter_process_finished(m_state.get(), m_generation)) return;

    // log message
    qDebug() << "Greeter stopped." << status;

    // clean up
    m_auth->deleteLater();
    m_auth = nullptr;

    if (status != Auth::HELPER_SUCCESS)
        LoginFailure::call(2, m_display->seat()->name(), QStringLiteral("Greeter helper exited with code %1").arg(int(status)));
    if (status == Auth::HELPER_TTY_ERROR) {
        Q_EMIT ttyFailed();
    } else if (status == Auth::HELPER_SESSION_ERROR) {
        Q_EMIT failed();
    }
}

bool Greeter::isRunning() const
{
    return m_auth && fllm_greeter_process_accepts(m_state.get(), m_generation) && m_auth->isActive();
}

void Greeter::authInfo(const QString &message, Auth::Info info)
{
    Q_UNUSED(info);
    qDebug() << "Information from greeter session:" << message;
}

void Greeter::authError(const QString &message, Auth::Error error)
{
    Q_UNUSED(error);
    qWarning() << "Error from greeter session:" << message;
    LoginFailure::call(2, m_display->seat()->name(), message);
}
}

#include "moc_Greeter.cpp"
