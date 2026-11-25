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

#ifndef PLASMALOGIN_DISPLAY_H
#define PLASMALOGIN_DISPLAY_H

#include <QDir>
#include <QObject>
#include <QPointer>

#include "Auth.h"
#include "Session.h"
#include "VirtualTerminal.h"
#include "core.h"
#include <memory>

class QLocalSocket;

namespace PLASMALOGIN
{
class Authenticator;
class DisplayServer;
class Seat;
class SocketServer;
class Greeter;

class Display : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(Display)
public:
    explicit Display(Seat *parent);
    ~Display();

    int terminalId() const;

    QString sessionType() const;
    QString reuseSessionId() const
    {
        return fllm_display_value(m_state.get(),1) ? stateText(2) : QString();
    }

    Seat *seat() const;
    void setAutoLogin(const QString &user, const QString &session);

public slots:
    bool start();
    void stop();

    void login(QLocalSocket *socket, const QString &user, const QString &password, const Session &session);

signals:
    void stopped();

    void loginFailed(QLocalSocket *socket);
    void loginSucceeded(QLocalSocket *socket);

private:
    bool startAuth(const QString &user, const QString &password, const Session &session);

    void startSocketServerAndGreeter();
    bool handleAutologinFailure();

    void queueGreeterStart();
    QString stateText(uint32_t field) const { return qtText(fllm_display_text(m_state.get(),field)); }
    void setStateText(uint32_t field,const QString &value) { fllm_display_set_text(m_state.get(),field,rustText(value)); }
    std::unique_ptr<FllmDisplayState,decltype(&fllm_display_free)> m_state{fllm_display_new(),fllm_display_free};

    VirtualTerminal::Terminal m_terminalId;
    VirtualTerminal::Terminal m_sessionTerminalId;


    Session m_autologinSession;

    Auth *m_auth{nullptr};
    Seat *m_seat{nullptr};
    SocketServer *m_socketServer{nullptr};
    QPointer<QLocalSocket> m_socket;
    Greeter *m_greeter{nullptr};

private slots:
    void slotRequestChanged();
    void slotAuthenticationFinished(const QString &user, bool success);
    void slotSessionStarted(bool success);
    void slotHelperFinished(Auth::HelperExitStatus status);
    void slotAuthInfo(const QString &message, Auth::Info info);
    void slotAuthError(const QString &message, Auth::Error error);
};
}

#endif // PLASMALOGIN_DISPLAY_H
