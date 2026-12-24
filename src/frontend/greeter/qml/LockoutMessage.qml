// SPDX-License-Identifier: LGPL-2.0-or-later
import QtQml

QtObject {
    required property int seconds
    readonly property string text: {
        if (seconds === -1) return i18nd("plasma_login", "Account locked. Contact your administrator to unlock it.");
        if (seconds <= 0) return "";
        const minutes = Math.floor(seconds / 60);
        const countdown = minutes.toLocaleString(Qt.locale(), 'f', 0) + ":" + (seconds % 60).toLocaleString(Qt.locale(), 'f', 0).padStart(2, (0).toLocaleString(Qt.locale(), 'f', 0));
        return i18nd("plasma_login", "Account locked. Try again in %1", "\u2068" + countdown + "\u2069");
    }
}
