// SPDX-License-Identifier: GPL-2.0-or-later
pragma Singleton
import QtQuick
import org.flufflinux.fllm.locker as Fllm

// All views share one interactive PAM conversation and its in-progress text.
QtObject {
    id: attempt
    property string passwordText: ""
    // KWin publishes output priority independently of Qt's screen list.
    // During hotplug either can arrive first, so only choose a live output.
    readonly property string primaryOutput: {
        const screens = Qt.application.screens;
        for (const name of Fllm.LockSession.outputOrder) {
            if (screens.some(screen => screen.name === name)) return name;
        }
        return screens[0]?.name ?? "";
    }
    property Item primarySurface
    property bool controlsVisible: false
    property bool fingerprintPrompt: false

    // All outputs share the last interaction, including across primary changes.
    // A keyboard wake must leave the pointer where the user put it.
    signal returnPointerToPrimary()
    function activity(pointer = false) {
        const center = pointer && !controlsVisible;
        controlsVisible = true;
        idleTimer.restart();
        if (center) returnPointerToPrimary();
    }
    readonly property Timer idleTimer: Timer {
        interval: 30000
        onTriggered: attempt.controlsVisible = false
    }
    onControlsVisibleChanged: {
        if (!controlsVisible) {
            idleTimer.stop();
            passwordText = "";
        }
    }

    property bool promptReady: false
    property bool pending: false
    property bool password: false
    property bool rejected: false

    // One read-only snapshot for all outputs. PAM alone enforces the lock.
    property int remaining: -2
    property double received: 0
    property int snapshot: -2

    function refresh() {
        Fllm.LockSession.requestLockout();
    }

    readonly property Connections response: Connections {
        target: Fllm.LockSession
        function onLockoutReceived(seconds) {
            // A nonblocking tally read can race PAM's exclusive file lock.
            // Keep the current deadline without extending its freshness.
            if (seconds === -2) {
                if (!attempt.retried) {
                    attempt.retried = true;
                    retry.start();
                }
                return;
            }
            retry.stop();
            attempt.retried = false;
            attempt.received = Date.now();
            attempt.snapshot = seconds;
            attempt.remaining = seconds;
            attempt.updateCountdown();
        }
    }
    property bool retried: false
    readonly property Timer retry: Timer {
        interval: 150
        onTriggered: attempt.refresh()
    }
    readonly property Timer poll: Timer {
        interval: 5000
        running: true
        triggeredOnStart: true
        repeat: true
        onTriggered: attempt.refresh()
    }
    // PAM records whole epoch seconds. Align updates to those boundaries
    // instead of counting timer firings, which may arrive early or late.
    function updateCountdown() {
        const now = Date.now();
        tick.stop();
        if (now < received || now - received > 15000) {
            remaining = -2;
        } else if (snapshot > 0) {
            remaining = Math.max(0, snapshot + Math.floor(received / 1000) - Math.floor(now / 1000));
        }
        if (remaining > 0 || remaining === -1) {
            tick.interval = 1010 - now % 1000;
            tick.start();
        }
    }
    readonly property Timer tick: Timer {
        onTriggered: attempt.updateCountdown()
    }

    function reset(hasPrompt = false) {
        promptReady = hasPrompt;
        pending = false;
        password = false;
        rejected = false;
    }
}
