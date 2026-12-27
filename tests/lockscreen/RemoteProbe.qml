    // SPDX-License-Identifier: GPL-2.0-or-later
    // Injected by smoke.sh into an isolated KScreenLocker test instance.
    property bool testSeatActive: true
    property bool testConnected: false
    TestCase { id: remoteDriver; when: false }
    Timer {
        interval: 150
        running: true
        repeat: true
        property int step: 0
        onTriggered: {
            if (!root.locked || !root.primaryView || !root.viewVisible || authenticator.unlocked) return;
            const button = remoteDriver.findChild(root, "loginSubmitButton");
            if (!button) return;
            switch (step) {
            case 0:
                root.testSeatActive = false;
                root.updateConnectionStatus();
                break;
            case 1:
                remoteDriver.keyClick(Qt.Key_A);
                break;
            case 2:
                if (root.canAuthenticate || button.enabled || credentials.field.text.length !== 1) return;
                root.testConnected = true;
                root.updateConnectionStatus();
                break;
            case 3:
                if (!LockAttempt.promptReady || !button.enabled || !root.canAuthenticate) return;
                root.testConnected = false;
                root.updateConnectionStatus();
                break;
            case 4:
                if (button.enabled || root.canAuthenticate || LockAttempt.promptReady || credentials.field.text.length) return;
                root.testConnected = true;
                root.updateConnectionStatus();
                remoteDriver.keyClick(Qt.Key_B);
                break;
            case 5:
                if (!button.enabled || !LockAttempt.promptReady || credentials.field.text.length !== 1) return;
                remoteDriver.keyClick(Qt.Key_Escape);
                break;
            case 6:
                if (button.enabled || LockAttempt.promptReady || credentials.field.text.length) return;
                console.log("FLLM remote prompt passed");
                stop();
                break;
            }
            ++step;
        }
    }
