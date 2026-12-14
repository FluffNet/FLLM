// Modified by FluffNet LLC, 2026-11-16.
// Modified by FluffNet LLC, 2026-10-30.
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

#ifndef SDDM_GREETERPROXY_H
#define SDDM_GREETERPROXY_H

#include <QObject>
#include <QVariantMap>

#include "Messages.h"

class QLocalSocket;

namespace PLASMALOGIN
{
class SessionModel;

class GreeterProxyPrivate;
class GreeterProxy : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString failureDetails READ failureDetails NOTIFY failureDetailsChanged)
    Q_PROPERTY(QVariantMap connectionStatuses READ connectionStatuses NOTIFY connectionStatusesChanged)
    Q_PROPERTY(bool fingerprintAvailable READ fingerprintAvailable NOTIFY fingerprintStatusChanged)
    Q_DISABLE_COPY(GreeterProxy)

public:
    explicit GreeterProxy(QObject *parent = 0);
    ~GreeterProxy();

    bool isConnected() const;
    QString failureDetails() const { return m_failureDetails; }
    QVariantMap connectionStatuses() const { return m_connectionStatuses; }
    void setSessionModel(SessionModel *model);
    bool fingerprintAvailable() const { return m_fingerprintAvailable; }

public slots:
    void dismissFailure();
    void selectFingerprintUser(const QString &user);
    void confirmFingerprint(const QString &user, PLASMALOGIN::SessionType sessionType, const QString &sessionFileName);
    void requestLockout(quint32 serial, const QString &username);
    void requestKeyboardConfig(quint32 serial, const QString &username);
    void login(const QString &user, const QString &password, const PLASMALOGIN::SessionType sessionType, const QString &sessionFileName) const;

private slots:
    void connected();
    void disconnected();
    void readyRead();
    void error();

signals:
    void failureDetailsChanged();
    void fingerprintStatusChanged();
    void fingerprintRetry();
    void fingerprintMatched(const QString &user);
    void connectionStatusesChanged();
    void lockoutReceived(quint32 serial, qint64 remaining);
    void keyboardConfigReceived(quint32 serial, const QString &settings);
    void daemonConnected();
    void informationMessage(const QString &message);

    void socketDisconnected();
    void loginFailed();
    void loginSucceeded();

private:
    GreeterProxyPrivate *d{nullptr};
    QString m_failureDetails;
    QVariantMap m_connectionStatuses;
    bool m_fingerprintAvailable = false;
};
}

#endif // SDDM_GREETERPROXY_H
