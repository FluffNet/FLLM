// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>
extern "C" int fllm_active_desktop_state(const char *seat);
extern "C" int fllm_vt_available(int,bool,int *);
namespace PLASMALOGIN {
inline int activeDesktopState(const QString &seat) {
    const auto name=seat.toUtf8();
    return fllm_active_desktop_state(name.constData());
}
}
