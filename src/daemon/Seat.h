// Modified by FluffNet LLC, 2026-11-16.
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

#ifndef PLASMALOGIN_SEAT_H
#define PLASMALOGIN_SEAT_H

#include "Display.h"
#include <QObject>
#include <QVector>
#include <optional>
#include <functional>

namespace PLASMALOGIN
{
class Display;

class Seat : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(Seat)
public:
    explicit Seat(const QString &name, QObject *parent = 0);
    ~Seat() override;

    const QString &name() const;
    Display *createDisplay();
    bool canTTY();
    bool tryLockFirstLogin();
    VirtualTerminal::Terminal availableVt() const;
    QString reusableSessionId(const QString &user, const QString &type, QString *error, QString *pin) const;
    QString revalidateReuse(const QString &user, const QString &type, const QString &pin) const;
    QString activateSession(const QString &sessionId, const std::function<bool()> &current) const;

private slots:
    void displayStopped();

private:
    void setupAutoLogin(Display *display);

    QString m_name;

    std::unique_ptr<FllmSeatPolicy,decltype(&fllm_seat_policy_free)> m_policy{fllm_seat_policy_new(),fllm_seat_policy_free};

    QVector<Display *> m_displays;
};
}

#endif // PLASMALOGIN_SEAT_H
