    // SPDX-License-Identifier: GPL-2.0-or-later
    // Injected into the private two-output test only. Never submit credentials.
    Component.onCompleted: console.log("FLLM_VIEW", root.objectName)
    TestCase { id: driver; when: false }
    Timer {
        interval: 900
        running: true
        onTriggered: {
            if (root.primaryView || LockAttempt.passwordText) return;
            wallpaperInput.forceActiveFocus();
            driver.keyClick(Qt.Key_B);
            driver.keyClick(Qt.Key_C);
        }
    }
    Timer {
        interval: 200
        running: true
        repeat: true
        property string previous: ""
        onTriggered: {
            const clockReady = clock.visible && clock.opacity > 0 && clock.parent.opacity > 0
                && clock.y > 0 && Math.abs(clock.x + clock.width / 2 - root.width / 2) <= 1
                && clock.children[0].text.length > 0 && clock.children[1].text.length > 0;
            // A live binding to the engine's last wallpaper can leave the
            // controls visible while Qt silently skips the cross-window blur.
            const ownWallpaper = unlockFader.viewWallpaper?.parent === root
                && unlockFader.viewWallpaper.visible;
            const unlock = ownWallpaper && unlockFader.source === unlockFader.viewWallpaper
                && unlockFader.factor === 1 && lockScreenRoot.visible && mainStack.visible && footer.visible
                && credentials.field.visible && credentials.field.text.length === 2
                && LockAttempt.primarySurface === lockScreenRoot;
            const background = ownWallpaper && !unlockFader.source && !lockScreenRoot.visible
                && !footer.visible && !mainStack.visible
                && !credentials.field.visible && !credentials.field.text.length;
            const mode = !clockReady ? "waiting" : unlock ? "unlock" : background ? "clock" : "waiting";
            if (mode === previous) return;
            previous = mode;
            console.log("FLLM_DISPLAY", root.Screen.name, mode);
        }
    }
