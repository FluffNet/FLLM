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

#ifndef PLASMALOGIN_GREETER_H
#define PLASMALOGIN_GREETER_H

#include <QObject>

#include "Auth.h"
#include "core.h"
#include <memory>

class QProcess;

namespace PLASMALOGIN
{
class Display;

class Greeter : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(Greeter)
public:
    explicit Greeter(Display *parent = 0);
    ~Greeter();

    void setSocket(const QString &socket);
    bool isRunning() const;

public slots:
    bool start();
    void stop();

private slots:
    void onRequestChanged();
    void onSessionStarted(bool success);
    void onHelperFinished(Auth::HelperExitStatus status);
    void authInfo(const QString &message, Auth::Info info);
    void authError(const QString &message, Auth::Error error);

signals:
    void ttyFailed();
    void failed();
    void displayServerFailed();

private:
    std::unique_ptr<FllmGreeterProcess, decltype(&fllm_greeter_process_free)> m_state{fllm_greeter_process_new(), fllm_greeter_process_free};
    uint64_t m_generation{0};

    Display *const m_display{nullptr};
    QString m_socket;

    Auth *m_auth{nullptr};

    static void insertEnvironmentList(QStringList names, QProcessEnvironment sourceEnv, QProcessEnvironment &targetEnv);
};
}

#endif // PLASMALOGIN_GREETER_H
