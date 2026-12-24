// SPDX-License-Identifier: GPL-2.0-or-later
// Only staged into a private copy by smoke.sh. Never submit credentials.
import QtQuick
import QtTest

FllmScreen {
    id: screen

    property var renewal
    property bool startedWithoutInput: false

    TestCase {
        id: driver
        when: false
    }

    Timer {
        interval: 750
        running: true
        onTriggered: {
            renewal = driver.findChild(screen, "lockAuthenticationRenewal");
            startedWithoutInput = renewal.running && !authenticator.unlocked && screen.locked;
            driver.keyClick(Qt.Key_A);
            driver.keyClick(Qt.Key_B);
        }
    }
    Timer {
        interval: 1600
        running: true
        onTriggered: {
            const field = driver.findChild(screen, "loginPasswordField");
            const button = driver.findChild(screen, "loginSubmitButton");
            if (!screen.viewVisible || !screen.locked || !field.visible || !field.activeFocus
                || field.text.length !== 2 || field.showPassword || authenticator.unlocked) return;
            const rtl = screen.LayoutMirroring.enabled;
            if ((button.x < field.x) !== rtl) return;

            driver.keyClick(Qt.Key_Home);
            driver.keyClick(Qt.Key_Right, Qt.ShiftModifier);
            if (field.selectionEnd - field.selectionStart !== 1) return;
            driver.keyClick(Qt.Key_Escape);
            if (field.text.length || field.showPassword || authenticator.unlocked) return;

            if (startedWithoutInput && renewal.running)
                console.log("FLLM authentication ready before input and after Escape");
            console.log("FLLM lock smoke passed", rtl ? "RTL" : "LTR");
        }
    }
}
