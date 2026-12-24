// SPDX-License-Identifier: GPL-2.0-or-later
// Only staged into a private copy by smoke.sh. Never submit credentials.
import QtQuick
import QtTest
import org.kde.kscreenlocker as ScreenLocker
import org.flufflinux.fllm.locker as Fllm
import org.kde.plasma.private.sessions

FllmScreen {
    id: screen

    property var renewal
    property bool startedWithoutInput: false
    property int pointerReturns: 0
    Connections {
        target: LockAttempt
        function onReturnPointerToPrimary() { ++screen.pointerReturns; }
    }

    TestCase {
        id: driver
        when: false
    }
    SessionManagement { id: capabilities }

    Timer {
        interval: 750
        running: true
        onTriggered: {
            renewal = driver.findChild(screen, "lockAuthenticationRenewal");
            startedWithoutInput = renewal.running && !authenticator.unlocked && screen.locked;
            driver.keyClick(Qt.Key_A);
            driver.keyClick(Qt.Key_B);
            screen.notification = i18nd("plasma_login", "Caps Lock is on");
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

            // Change the test row's layout model without changing the host's
            // keyboard. Exercise the actual field indicator in both directions.
            const panel = driver.findChild(screen, "lockCredentials");
            const badge = driver.findChild(screen, "password-layout-code");
            panel.layouts = ["us", "gb", "il", "ara", "de"].map(id => ({shortName: id}));
            const expected = ["EN", "EN", "HE", "AR", "DE"];
            for (let i = 0; i < expected.length; ++i) {
                panel.activeLayout = i;
                if (!badge.visible || badge.text !== expected[i]) return;
            }
            panel.activeLayout = -1;
            if (badge.visible || badge.text) return;
            panel.activeLayout = 0;
            panel.layouts = [{shortName: "us"}];
            if (badge.visible || badge.text || !field.activeFocus || field.text.length !== 2) return;

            // Exercise Plasma's real LockOsd without switching the host keyboard.
            const osd = driver.findChild(screen, "onScreenDisplay");
            if (!osd) return;
            for (const layout of ["English (US)", "עברית (IL)"]) {
                osd.showingProgress = false;
                osd.osdValue = layout;
                osd.icon = "keyboard-layout";
                osd.show();
                if (osd.visible) {
                    console.error("Duplicate keyboard layout overlay", layout);
                    return;
                }
                osd.showingProgress = true;
                osd.osdValue = 50;
                osd.icon = "input-keyboard-brightness";
                osd.show();
                if (!osd.visible) return;
            }
            if (!field.activeFocus || field.text.length !== 2) return;

            // Toggle just the display state, without touching the real RDP marker.
            const label = driver.findChild(screen, "connectionStatusLabel");
            if (!label || !label.visible || label.mapToItem(field, 0, label.height).y > 0) return;
            const notice = driver.findChild(screen, "loginNotificationLabel");
            const selector = driver.findChild(screen, "authenticationTypeRow");
            if (!notice || !notice.text || !selector || notice.font.pointSize !== label.font.pointSize) return;
            if (!selector.visible) {
                const gap = notice.mapToItem(label, 0, 0).y - label.height;
                if (gap < -1 || gap > 1) return;
            }
            const inputGap = field.mapToItem(notice, 0, 0).y - notice.height;
            if (inputGap < 0 || inputGap > notice.height / 2) return;
            screen.remoteConnected = false;
            if (label.text !== i18nd("plasma_login", "Signed in")) return;
            screen.remoteConnected = true;
            if (label.text !== i18nd("plasma_login", "Connected remotely")) return;
            screen.updateConnectionStatus();
            if (field.text.length !== 2 || !field.activeFocus) return;

            const error = driver.findChild(screen, "authenticationErrorLabel");
            screen.notification = "";
            screen.failure = i18nd("plasma_login", "Incorrect password");
            if (!error.visible || error.text !== screen.failure) return;
            const zero = (0).toLocaleString(Qt.locale(), 'f', 0);
            const one = (1).toLocaleString(Qt.locale(), 'f', 0);
            Fllm.LockSession.lockoutReceived(61);
            const value = "\u2068" + one + ":" + zero + one + "\u2069";
            if (!error.visible || error.text !== i18nd("plasma_login", "Account locked. Try again in %1", value)
                || screen.failure || error.horizontalAlignment !== Text.AlignLeft) return;
            Fllm.LockSession.lockoutReceived(-2);
            if (LockAttempt.remaining !== 61) return;
            Fllm.LockSession.lockoutReceived(-1);
            if (error.text !== i18nd("plasma_login", "Account locked. Contact your administrator to unlock it.")) return;
            LockAttempt.received -= 16000;
            LockAttempt.updateCountdown();
            if (error.visible) return;
            Fllm.LockSession.lockoutReceived(1);
            LockAttempt.received -= 1000;
            LockAttempt.updateCountdown();
            if (error.visible || field.text.length !== 2 || !field.activeFocus) return;

            const finger = driver.findChild(screen, "fingerprintIndicator");
            const retry = driver.findChild(screen, "fingerprintRetryMessage");
            LockAttempt.fingerprintPrompt = true;
            if (!finger.visible || !finger.Accessible.name || retry.visible) return;
            LockAttempt.fingerprintPrompt = false;
            if (finger.visible || retry.visible || field.text.length !== 2) return;
            field.showPassword = true;
            if (!field.showPassword) return;
            field.showPassword = false;

            // Check the actual controls without invoking a session action.
            const switchUser = driver.findChild(screen, "lockSwitchUserButton");
            const accounts = Fllm.LockSession.loginUserCount;
            if (!switchUser || !Number.isInteger(accounts)) return;
            console.log("FLLM switch user", accounts, capabilities.canSwitchUser, switchUser.visible);
            if (switchUser.visible !== (accounts >= 2 && capabilities.canSwitchUser)) return;
            const nameFont = screen.accountNameFont;
            let previous = null;
            for (const id of ["lockSleepButton", "lockHibernateButton", "lockSwitchUserButton"]) {
                const action = driver.findChild(screen, id);
                if (!action) return;
                if (!action.visible) continue;
                const caption = driver.findChild(action, "sessionActionLabel");
                if (!caption || !caption.visible || caption.width <= 0 || caption.text !== action.Accessible.name
                    || caption.font.pointSize !== nameFont.pointSize || caption.font.weight !== nameFont.weight
                    || caption.paintedWidth > caption.width + 1) return;
                const icon = driver.findChild(action, "sessionActionIcon");
                if (!icon || !icon.visible || (icon.x < caption.x) !== rtl) return;
                const pos = action.mapToItem(screen, 0, 0);
                if (!action.enabled || !action.Accessible.name || !action.icon.name
                    || (pos.x + action.width / 2 < screen.width / 2) !== rtl
                    || pos.x < 0 || pos.x + action.width > screen.width
                    || pos.y < 0 || pos.y + action.height > screen.height) return;
                if (previous && (previous.x !== pos.x || previous.bottom >= pos.y)) return;
                previous = {x: pos.x, bottom: pos.y + action.height};
            }
            driver.keyClick(Qt.Key_Home);
            driver.keyClick(Qt.Key_Right, Qt.ShiftModifier);
            if (field.selectionEnd - field.selectionStart !== 1) return;
            field.showPassword = true;
            driver.keyClick(Qt.Key_Escape);
            if (field.text.length || field.showPassword || authenticator.unlocked) return;

            // Exercise the gap between respond() and PAM's reply without
            // submitting anything to the host's authentication stack.
            driver.keyClick(Qt.Key_A);
            LockAttempt.promptReady = false;
            LockAttempt.password = true;
            LockAttempt.pending = true;
            screen.clearPassword();
            if (!field.readOnly || button.enabled) return;
            for (let i = 0; i < 32; ++i) driver.keyClick(Qt.Key_X);
            if (field.text.length) return;

            // The shake must not disable the field. Editing dismisses the
            // error, but the delayed completion must still preserve this edit.
            authenticator.loginFailedDelayStarted(ScreenLocker.Authenticator.None, null, 1200000);
            if (!field.enabled || field.readOnly || !field.activeFocus || !error.visible) return;
            driver.keyClick(Qt.Key_B);
            if (field.text.length !== 1 || button.enabled || error.visible) return;
            authenticator.failed(ScreenLocker.Authenticator.None, null);
            if (field.text.length !== 1 || error.visible || LockAttempt.pending) return;
            driver.keyClick(Qt.Key_C);
            if (field.text.length !== 2 || !field.activeFocus) return;
            driver.keyClick(Qt.Key_Escape);
            if (field.text.length || authenticator.unlocked) return;

            // Only the first pointer interaction after idle requests a warp.
            if (LockAttempt.controlsVisible || LockAttempt.idleTimer.running
                || LockAttempt.idleTimer.interval !== 30000 || screen.pointerReturns !== 0) return;
            driver.mouseMove(screen, 15, 15);
            driver.mouseMove(screen, 35, 35);
            if (!LockAttempt.controlsVisible || !LockAttempt.idleTimer.running
                || screen.pointerReturns !== 1) return;
            driver.keyClick(Qt.Key_Escape);
            driver.keyClick(Qt.Key_A);
            if (!LockAttempt.controlsVisible || field.text.length !== 1 || screen.pointerReturns !== 1) return;
            // Simulate the separate panel's activity without entering text.
            // Only a visible keyboard on active controls may renew the timer.
            const watcher = driver.findChild(screen, "lockKeyboardActivity");
            LockAttempt.idleTimer.stop();
            panel.keyboardVisible = false;
            watcher.dbusUserActivity();
            if (LockAttempt.idleTimer.running) return;
            panel.keyboardVisible = true;
            watcher.dbusUserActivity();
            if (!LockAttempt.idleTimer.running || screen.pointerReturns !== 1 || field.text.length !== 1) return;
            LockAttempt.idleTimer.triggered();
            watcher.dbusUserActivity();
            if (LockAttempt.idleTimer.running || screen.pointerReturns !== 1) return;
            if (LockAttempt.controlsVisible || field.text.length || !screen.locked) return;

            if (startedWithoutInput && renewal.running)
                console.log("FLLM authentication ready before input and after Escape");
            console.log("FLLM lock smoke passed", rtl ? "RTL" : "LTR");
        }
    }
}
