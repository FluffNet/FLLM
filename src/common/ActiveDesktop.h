// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QString>
#include <cstdlib>
#include <systemd/sd-login.h>

namespace PLASMALOGIN
{
// Query logind before starting a greeter, not from the forked child.
inline QString activeDesktopSession(const QString &seat)
{
    char *session = nullptr;
    char *sessionClass = nullptr;
    char *type = nullptr;
    QString result;
    if (sd_seat_get_active(seat.toUtf8().constData(), &session, nullptr) >= 0
        && sd_session_get_class(session, &sessionClass) >= 0
        && sd_session_get_type(session, &type) >= 0
        && (QString::fromUtf8(sessionClass) == QLatin1String("user") || QString::fromUtf8(sessionClass) == QLatin1String("user-early"))
        && (QString::fromUtf8(type) == QLatin1String("wayland") || QString::fromUtf8(type) == QLatin1String("x11"))) {
        result = QString::fromUtf8(session);
    }
    std::free(type);
    std::free(sessionClass);
    std::free(session);
    return result;
}
}
