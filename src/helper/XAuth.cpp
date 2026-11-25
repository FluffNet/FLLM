/***************************************************************************
 * SPDX-FileCopyrightText: 2023 Fabian Vogt <fvogt@suse.de>
 * SPDX-FileCopyrightText: 2021 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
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

#include "XAuth.h"
#include "Constants.h"
#include <QFile>
#include <QDebug>
namespace PLASMALOGIN {
static FllmBytes bytes(const QByteArray &value){return {reinterpret_cast<const unsigned char *>(value.constData()),size_t(value.size())};}
static QByteArray copy(FllmBytes value){return QByteArray(reinterpret_cast<const char *>(value.data),qsizetype(value.len));}
XAuth::XAuth(){const QByteArray directory(RUNTIME_DIR);m_state.reset(fllm_xauth_new(bytes(directory)));}
QString XAuth::authDirectory() const{return QFile::decodeName(copy(fllm_xauth_field(m_state.get(),0)));}
void XAuth::setAuthDirectory(const QString &path){const auto encoded=QFile::encodeName(path);if(!fllm_xauth_directory(m_state.get(),bytes(encoded)))qWarning()<<"Cannot change the original X11 authority directory after setup";}
QString XAuth::authPath() const{return QFile::decodeName(copy(fllm_xauth_field(m_state.get(),1)));}
QByteArray XAuth::cookie() const{return copy(fllm_xauth_field(m_state.get(),2));}
void XAuth::setup(){if(!fllm_xauth_setup(m_state.get()))qFatal("Failed to create original X11 authority: %s",copy(fllm_xauth_field(m_state.get(),3)).constData());}
bool XAuth::addCookie(const QString &display){const auto encoded=display.toUtf8();const bool result=fllm_xauth_add(m_state.get(),bytes(encoded));if(!result)qWarning()<<"X11 authority write failed:"<<copy(fllm_xauth_field(m_state.get(),3));return result;}
bool XAuth::writeCookieToFile(const QString &display,const QString &path,QByteArray cookie){const auto number=display.toUtf8(),file=QFile::encodeName(path);return fllm_xauth_write(bytes(number),bytes(file),bytes(cookie));}
}
