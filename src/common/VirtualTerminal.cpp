/***************************************************************************
 * SPDX-FileCopyrightText: 2015 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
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

#include "VirtualTerminal.h"
#include "core.h"
#include <linux/kd.h>
#include <linux/vt.h>
#include <fcntl.h>
#include <utility>
static_assert(VT_OPENQRY==0x5600 && VT_GETMODE==0x5601 && VT_SETMODE==0x5602 && VT_GETSTATE==0x5603);
static_assert(VT_RELDISP==0x5605 && VT_ACTIVATE==0x5606 && VT_WAITACTIVE==0x5607);
static_assert(KDSETMODE==0x4b3a && KDGETMODE==0x4b3b && KD_TEXT==0 && KD_GRAPHICS==1);
static_assert(VT_AUTO==0 && VT_PROCESS==1 && VT_ACKACQ==2 && sizeof(vt_mode)==8 && sizeof(vt_stat)==6);
static_assert(O_RDWR==2 && O_NOCTTY==0x100 && O_CLOEXEC==0x80000);
namespace PLASMALOGIN::VirtualTerminal {
const char *defaultVtPath = "/dev/tty0";
Terminal::Terminal(int tty, FileDescriptor ttyFd) : m_tty(tty),m_ttyFd(std::move(ttyFd)) {}
bool Terminal::isValid() const { return m_tty>0; }
int Terminal::tty() const { return m_tty; }
const FileDescriptor &Terminal::ttyFd() const { return m_ttyFd; }
QString path(int vt) { return QStringLiteral("/dev/tty%1").arg(vt); }
int currentVt() { return fllm_vt_current(); }
Terminal openVt(int vt) {
    const auto fd=fllm_vt_open(vt);
    return fd<0 ? Terminal{} : Terminal{vt,FileDescriptor(fd)};
}
Terminal setUpNewVt() {
    int32_t fd=-1;
    const auto vt=fllm_vt_allocate(&fd);
    return vt<0 ? Terminal{} : Terminal{vt,FileDescriptor(fd)};
}
void jumpToVt(int vt,bool automatic) { fllm_vt_jump(vt,automatic); }
}
