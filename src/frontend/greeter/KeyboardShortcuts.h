// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QKeySequence>

inline bool compositorOwnsLayoutShortcut(const QKeySequence &sequence)
{
    // These gestures are always installed in the greeter's XKB keymap.
    // Importing an equivalent KDE action as a QShortcut switches twice.
    return sequence == QKeySequence(Qt::ALT | Qt::Key_Shift)
        || sequence == QKeySequence(Qt::SHIFT | Qt::Key_Alt)
        || sequence == QKeySequence(Qt::META | Qt::Key_Space);
}
