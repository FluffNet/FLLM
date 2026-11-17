// Modified by FluffNet LLC, 2026-10-30.
/*
    SPDX-FileCopyrightText: 2016 David Edmundson <davidedmundson@kde.org>
    SPDX-FileCopyrightText: 2025 Thomas Duckworth <tduck@filotimoproject.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

import QtQuick
import QtQuick.Layouts

import org.kde.plasma.clock as PlasmaClock
import org.kde.plasma.login as PlasmaLogin
import org.kde.plasma.components as PlasmaComponents3
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: root

    // Reserve the clock geometry while the selected account locale is loading.
    opacity: PlasmaLogin.Keyboard.localeResolved ? 1 : 0

    readonly property var dateLocale: PlasmaLogin.Keyboard.dateLocale.length
        ? Qt.locale(PlasmaLogin.Keyboard.dateLocale) : Qt.locale()
    // Weekday words follow the live interface language, independently of
    // the selected regional date and time formats.
    readonly property var weekdayLocale: Qt.uiLanguage.length ? Qt.locale(Qt.uiLanguage) : Qt.locale()
    readonly property string clockFormat: PlasmaLogin.Settings.clockFormat === "24h" ? "HH:mm"
        : PlasmaLogin.Settings.clockFormat === "12h" ? "h:mm AP" : dateLocale.timeFormat(Locale.ShortFormat)
    readonly property string numericDateFormat: dateLocale.name.startsWith("he_")
        ? "dd/MM/yyyy" : dateLocale.dateFormat(Locale.ShortFormat)
    function dateText(date) {
        // Preserve native date markers, with the weekday first and separated.
        if (/^(ja|zh|ko)(_|$)/.test(dateLocale.name)) {
            const weekday = date.toLocaleDateString(weekdayLocale, "dddd");
            const format = dateLocale.dateFormat(Locale.LongFormat)
                .replace(/dddd|ddd/g, "").trim();
            return String.fromCharCode(0x2068) + weekday + "  "
                + date.toLocaleDateString(dateLocale, format) + String.fromCharCode(0x2069);
        }
        return (weekdayLocale.textDirection === Qt.RightToLeft ? String.fromCharCode(0x200f) : String.fromCharCode(0x200e))
            + String.fromCharCode(0x2068) + date.toLocaleDateString(weekdayLocale, "dddd") + "\u2069 "
            + String.fromCharCode(0x2068) + date.toLocaleDateString(dateLocale, numericDateFormat) + String.fromCharCode(0x2069);
    }
    readonly property bool softwareRendering: GraphicsInfo.api === GraphicsInfo.Software

    PlasmaComponents3.Label {
        color: GreeterForeground.color
        text: timeSource.dateTime.toLocaleTimeString(root.dateLocale, root.clockFormat)
        textFormat: Text.PlainText
        style: root.softwareRendering ? Text.Outline : Text.Normal
        styleColor: root.softwareRendering ? Kirigami.Theme.backgroundColor : "transparent" //no outline, doesn't matter
        font.pointSize: Math.round(Kirigami.Theme.defaultFont.pointSize * 7.2)
        font.weight: Font.DemiBold
        font.letterSpacing: -3.0
        font.wordSpacing: 3.0
        font.features: { "tnum": 1 }
        renderType: Text.NativeRendering // looks better than QtTextRendering at large size, while CurveRendering suffers from jagged diagonals with some fonts (QTBUG-146898)
        Layout.alignment: Qt.AlignHCenter
    }
    PlasmaComponents3.Label {
        color: GreeterForeground.color
        text: root.dateText(timeSource.dateTime)
        textFormat: Text.PlainText
        style: root.softwareRendering ? Text.Outline : Text.Normal
        styleColor: root.softwareRendering ? Kirigami.Theme.backgroundColor : "transparent" //no outline, doesn't matter
        font.pointSize: Math.round(Kirigami.Theme.defaultFont.pointSize * 2.4)
        renderType: Text.NativeRendering // looks better than QtTextRendering at large sizes, while CurveRendering suffers from jagged diagonals with some fonts (QTBUG-146898)
        Layout.alignment: Qt.AlignHCenter
    }

    PlasmaClock.Clock {
        id: timeSource
        trackSeconds: root.clockFormat.includes("s")
    }
}
