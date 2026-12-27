// Modified by FluffNet LLC, 2026-11-16.
// Modified by FluffNet LLC, 2026-10-30.
/*
 *  SPDX-FileCopyrightText: 2026 Oliver Beard <olib141@outlook.com>
 *
 *  SPDX-License-Identifier: LGPL-2.0-or-later
 */

pragma Singleton

import QtQuick

import org.kde.plasma.workspace.keyboardlayout as Keyboards
import org.kde.plasma.login as PlasmaLogin

Item {
    id: greeterState

    enum LoginState {
        UserList = 0,
        UserPrompt = 1
    }

    QtObject {
        id: internal

        property var activeWindow: null
    }

    // One controller for all greeter windows. Collapse rapid account changes
    // and output hotplug into the latest profile, with one KWin write in flight.
    Timer {
        id: scaleUpdate
        interval: 100
        readonly property bool resolved: PlasmaLogin.Keyboard.localeResolved
        readonly property var screens: Qt.application.screens
        property bool busy: false
        property bool pending: false
        function schedule() {
            if (!PlasmaLogin.DisplayScale.enabled || !resolved) return;
            pending = true;
            if (!busy) restart();
        }
        onResolvedChanged: schedule()
        onScreensChanged: schedule()
        Component.onCompleted: schedule()
        onTriggered: {
            if (!resolved || busy) return;
            pending = false;
            busy = true;
            PlasmaLogin.DisplayScale.refresh();
        }
    }
    Connections {
        target: PlasmaLogin.DisplayScale
        function onFinished() {
            scaleUpdate.busy = false;
            if (scaleUpdate.pending) scaleUpdate.schedule();
        }
    }

    Binding {
        target: PlasmaLogin.BlurScreenBridge
        property: "activeWindow"
        value: internal.activeWindow
    }

    readonly property var activeWindow: internal.activeWindow
    // Keep the designated login window even while its controls are idle.
    property var loginWindow: null

    // Shared state

    readonly property int beyondUserLimit: PlasmaLogin.UserModel.rowCount() === 0 || PlasmaLogin.UserModel.rowCount() > 7

    property int loginState: GreeterState.LoginState.UserList

    onLoginStateChanged: {
        clearPasswords();

        if (greeterState.loginState == GreeterState.LoginState.UserList) {
            let user = PlasmaLogin.UserModel.data(PlasmaLogin.UserModel.index(greeterState.userListIndex, 0), PlasmaLogin.UserModel.NameRole);
            updateSessionForUser(user);
        }
    }

    property int sessionIndex: {
        // indexOfData will return -1 if passed an empty string, which these are by default
        let preselectedSessionIndex = PlasmaLogin.SessionModel.indexOfData(PlasmaLogin.Settings.preselectedSession, PlasmaLogin.SessionModel.FileNameRole);
        let lastLoggedInSessionIndex = PlasmaLogin.SessionModel.indexOfData(getLastLoggedInSessionForUser(PlasmaLogin.StateConfig.lastLoggedInUser), PlasmaLogin.SessionModel.FileNameRole);

        if (preselectedSessionIndex != -1) {
            return preselectedSessionIndex;
        } else if (lastLoggedInSessionIndex != -1) {
            return lastLoggedInSessionIndex;
        } else {
            return 0;
        }
    }

    property int userListIndex: {
        // indexOfData will return -1 if passed an empty string, which these are by default
        let preselectedUserIndex = PlasmaLogin.UserModel.indexOfData(PlasmaLogin.Settings.preselectedUser, PlasmaLogin.UserModel.NameRole);
        let lastLoggedInUserIndex = PlasmaLogin.UserModel.indexOfData(PlasmaLogin.StateConfig.lastLoggedInUser, PlasmaLogin.UserModel.NameRole);

        if (preselectedUserIndex != -1) {
            return preselectedUserIndex;
        } else if (lastLoggedInUserIndex != -1) {
            return lastLoggedInUserIndex;
        } else {
            return 0;
        }
    }

    onUserListIndexChanged: {
        let user = PlasmaLogin.UserModel.data(PlasmaLogin.UserModel.index(greeterState.userListIndex, 0), PlasmaLogin.UserModel.NameRole);
        updateSessionForUser(user);
    }

    property string userListPassword: ""

    property string userPromptUsername: ""
    property string userPromptPassword: ""

    onUserPromptUsernameChanged: {
        updateSessionForUser(greeterState.userPromptUsername);
    }

    readonly property string selectedUsername: loginState === GreeterState.LoginState.UserList && !beyondUserLimit
        ? (PlasmaLogin.UserModel.data(PlasmaLogin.UserModel.index(userListIndex, 0), PlasmaLogin.UserModel.NameRole) ?? "")
        : userPromptUsername
    onSelectedUsernameChanged: {
        clearPasswords();
        PlasmaLogin.Authenticator.selectFingerprintUser(selectedUsername);
        PlasmaLogin.Keyboard.selectUser(selectedUsername);
        PlasmaLogin.Lockout.selectUser(selectedUsername);
    }
    Component.onCompleted: {
        PlasmaLogin.Authenticator.selectFingerprintUser(selectedUsername);
        PlasmaLogin.Keyboard.selectUser(selectedUsername);
        PlasmaLogin.Lockout.selectUser(selectedUsername);
    }

    property bool showPassword: false

    // Shared functionality

    property bool greeterHasSessionButtonPopup: false
    property bool greeterHasFooterPopup: false
    Connections {
        target: PlasmaLogin.Keyboard
        function onVirtualKeyboardActivity(): void {
            greeterState.activateWindow(greeterState.loginWindow);
        }
    }

    signal screenOffRequested()
    signal dismissMenus()
    signal returnPointerToLoginDisplay()

    function pointerActivity(): void {
        const waking = internal.activeWindow === null;
        activateWindow(loginWindow);
        if (waking && internal.activeWindow) returnPointerToLoginDisplay();
    }

    Timer {
        id: greeterTimeoutTimer
        running: false
        interval: Math.max(5, PlasmaLogin.Settings.controlsTimeout) * 1000
        onTriggered: {
            if (PlasmaLogin.Authenticator.failureDetails.length > 0) { restart(); return; }
            if (internal.activeWindow) {
                greeterState.showPassword = false;
                timeoutWindow(internal.activeWindow);
                dismissMenus();
                PlasmaLogin.Keyboard.requestVirtualKeyboard(false);
                Keyboards.KWinVirtualKeyboard.active = false;
                if (screenOffTimer.interval > 0) {
                    screenOffTimer.start();
                }
            }
        }
    }

    Timer {
        id: screenOffTimer
        running: false
        interval: PlasmaLogin.Settings.screenOffTimeout * 1000
        onTriggered: {
            if (PlasmaLogin.Authenticator.failureDetails.length > 0) { restart(); return; }
            greeterState.clearPasswords();
            greeterState.screenOffRequested();
        }
    }

    function clearPasswords(): void {
        userListPassword = "";
        userPromptPassword = "";
    }

    function activateWindow(window): void {
        if (!window || !window.contentItem.children.some(item => item.loginDisplay === true)) {
            return;
        }

        internal.activeWindow = window;

        window.requestActivate();

        screenOffTimer.stop();

        greeterTimeoutTimer.restart();
    }

    function timeoutWindow(window): void {
        if (internal.activeWindow == window) {
            internal.activeWindow = null;
        }

        greeterTimeoutTimer.stop();
        screenOffTimer.stop();
    }

    // Remember last logged in user/session

    property string lastLoggedInUser
    property string lastLoggedInSession

    function handleLoginRequest(username, password) {
        greeterState.lastLoggedInUser = username;

        let sessionType = PlasmaLogin.SessionModel.data(PlasmaLogin.SessionModel.index(greeterState.sessionIndex, 0), PlasmaLogin.SessionModel.TypeRole)
        let sessionFileName = PlasmaLogin.SessionModel.data(PlasmaLogin.SessionModel.index(greeterState.sessionIndex, 0), PlasmaLogin.SessionModel.FileNameRole)
        greeterState.lastLoggedInSession = sessionFileName;

        PlasmaLogin.Authenticator.login(username, password, sessionType, sessionFileName);
    }

    property var lastLoggedInSessions: {
        let lastLoggedInUser = PlasmaLogin.StateConfig.lastLoggedInUser;
        let sessionsJson = PlasmaLogin.StateConfig.lastLoggedInSession;
        let result = {};
        if (sessionsJson !== "") {
            try {
                result = JSON.parse(sessionsJson);
            } catch (e) {
                if (lastLoggedInUser !== "") {
                    result[lastLoggedInUser] = sessionsJson;
                }
            }
        }

        for (let user in result) {
            if (PlasmaLogin.UserModel.indexOfData(user, PlasmaLogin.UserModel.NameRole) === -1) {
                delete result[user];
            }
        }
        
        return result;
    }

    function getLastLoggedInSessionForUser(username) {
        return greeterState.lastLoggedInSessions[username] ?? -1;
    }

    function setLastLoggedInSessionForUser(username, sessionPath) {
        greeterState.lastLoggedInSessions[username] = sessionPath;
        PlasmaLogin.StateConfig.lastLoggedInSession = JSON.stringify(greeterState.lastLoggedInSessions);
    }

    function updateSessionForUser(username) {
        let session = getLastLoggedInSessionForUser(username);
        let lastLoggedInSessionIndex = PlasmaLogin.SessionModel.indexOfData(session, PlasmaLogin.SessionModel.FileNameRole);
        if (lastLoggedInSessionIndex != -1) {
            greeterState.sessionIndex = lastLoggedInSessionIndex;
        }
    }

    Connections {
        target: PlasmaLogin.Authenticator

        function onFingerprintMatched(user) {
            if (user !== greeterState.selectedUsername) return;
            const session = PlasmaLogin.SessionModel.index(greeterState.sessionIndex, 0);
            const type = PlasmaLogin.SessionModel.data(session, PlasmaLogin.SessionModel.TypeRole);
            const filename = PlasmaLogin.SessionModel.data(session, PlasmaLogin.SessionModel.FileNameRole);
            if (!filename) return;

            // Invalidate pending power actions before handing the match to the daemon.
            greeterState.dismissMenus();
            greeterState.lastLoggedInUser = user;
            greeterState.lastLoggedInSession = filename;
            PlasmaLogin.Authenticator.confirmFingerprint(user, type, filename);
        }

        function onLoginSucceeded() {
            PlasmaLogin.StateConfig.lastLoggedInUser = greeterState.lastLoggedInUser;
            setLastLoggedInSessionForUser(greeterState.lastLoggedInUser, greeterState.lastLoggedInSession);
            PlasmaLogin.StateConfig.save();
        }

        function onLoginFailed() {
            clearPasswords();
        }
    }
}
