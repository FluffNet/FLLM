/***************************************************************************
 * SPDX-FileCopyrightText: 2025 David Edmundson <davidedmundson@kde.org>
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

#include "Session.h"
#include <KSharedConfig>
#include <KConfigGroup>
#include <QFile>
#include <QStandardPaths>
namespace PLASMALOGIN {
Session::Session():Session(WaylandSession,QString()){}
Session::Session(Type type,const QString &name):m_state(fllm_session_definition_new(uint32_t(type),rustText(name)),fllm_session_definition_free){}
Session Session::create(Type type,const QString &name) {
    Session result(type,name);
    const auto lookup=result.text(0);
    if(lookup.isEmpty())return Session();
    const auto path=QStandardPaths::locate(QStandardPaths::GenericDataLocation,lookup);
    if(path.isEmpty()||!QFile::exists(path))return Session();
    const auto config=KSharedConfig::openConfig(path,KConfig::SimpleConfig);
    const auto group=config->group(QStringLiteral("Desktop Entry"));
    const auto filename=config->name(),label=group.readEntry(QStringLiteral("Name")),command=group.readEntry(QStringLiteral("Exec")),desktops=group.readEntry(QStringLiteral("DesktopNames"));
    if(!fllm_session_definition_load(result.m_state.get(),rustText(filename),rustText(label),rustText(command),rustText(desktops)))return Session();
    return result;
}
bool Session::isValid() const{return m_state && fllm_session_definition_value(m_state.get(),0);}
Session::Type Session::type() const{return m_state ? Type(fllm_session_definition_value(m_state.get(),1)) : WaylandSession;}
QString Session::name() const{return text(1);}
QString Session::fileName() const{return text(2);}
QString Session::desktopSession() const{return text(2);}
QString Session::xdgSessionType() const{return text(5);}
QString Session::exec() const{return text(3);}
QString Session::desktopNames() const{return text(4);}
} // namespace PLASMALOGIN
