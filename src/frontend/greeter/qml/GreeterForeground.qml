// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
pragma Singleton
import QtQuick
import org.kde.kirigami as Kirigami
Item {
    // Independent of disabled authentication controls and window focus.
    Kirigami.Theme.inherit: false
    Kirigami.Theme.colorSet: Kirigami.Theme.Complementary
    readonly property color normal: Kirigami.Theme.textColor
    readonly property real brightness: 0.2126 * normal.r + 0.7152 * normal.g + 0.0722 * normal.b
    readonly property color color: Qt.rgba(brightness, brightness, brightness, normal.a)
}
