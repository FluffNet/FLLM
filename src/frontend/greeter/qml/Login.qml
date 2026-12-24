// Modified by FluffNet LLC, 2026-10-30.
/*
 * SPDX-FileCopyrightText: Oliver Beard
 * SPDX-FileCopyrightText: David Edmundson
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

import org.kde.breeze.components

import QtQuick 2.15
import QtQuick.Layouts 1.15
import QtQuick.Controls 2.15 as QQC2

import org.kde.plasma.components 3.0 as PlasmaComponents3
import org.kde.kirigami 2.20 as Kirigami

import org.kde.plasma.login as PlasmaLogin

LoginScreen {
    id: root
    readonly property alias passwordBox: credentials.field
    readonly property alias loginButton: credentials.button
    property Item mainPasswordBox: passwordBox
    property alias authenticationError: credentials.authenticationError
    property alias centerAuthenticationError: credentials.centerAuthenticationError
    readonly property var connectionStatuses: PlasmaLogin.Authenticator.connectionStatuses
    reserveConnectionStatus: Object.keys(connectionStatuses).length > 0

    // Keep account positions stable when the selected user's language changes.
    Item {
        visible: false
        Binding { target: root.userList; property: "LayoutMirroring.enabled"; value: false }
        Binding { target: root.userList; property: "LayoutMirroring.childrenInherit"; value: true }
        Binding { target: root.userList; property: "layoutDirection"; value: Qt.LeftToRight }
        Binding { target: root.userList; property: "delegate"; value: profileUserDelegate }
    }

    property Component profileUserDelegate: Component {
        ProfileDelegate {
            id: avatar
            required property int index
            required property string icon
            required property string realName
            required property var model
            avatarPath: icon || ""
            iconSource: model.iconName || "user-identity"
            name: realName || model.name
            userName: model.name
            connectionStatus: {
                switch (root.connectionStatuses[String(model.uid)]) {
                case 1: return i18nd("plasma_login", "Signed in");
                case 2: return i18nd("plasma_login", "Connected remotely");
                default: return "";
                }
            }
            needsPassword: model.needsPassword !== undefined ? model.needsPassword : true
            fontSize: root.userList.fontSize
            width: root.userList.userItemWidth
            height: root.userList.userItemHeight
            constrainText: root.userList.constrainText
            isCurrent: ListView.isCurrentItem
            onClicked: {
                root.userList.currentIndex = index;
                root.userList.userSelected();
            }

        }
    }

    property bool showUsernamePrompt: !showUserList

    property bool loginScreenUiVisible: false
    onLoginScreenUiVisibleChanged: {
        if (loginScreenUiVisible) Qt.callLater(focusFirstVisibleFormControl);
    }
    readonly property bool keyboardReady: PlasmaLogin.Keyboard.ready
    onKeyboardReadyChanged: {
        // Typing a username can refresh the keyboard configuration for that account.
        if (keyboardReady && loginScreenUiVisible && !showUsernamePrompt)
            Qt.callLater(focusFirstVisibleFormControl);
    }

    //the y position that should be ensured visible when the on screen keyboard is visible
    property int visibleBoundary: mapFromItem(loginButton, 0, 0).y
    onHeightChanged: visibleBoundary = mapFromItem(loginButton, 0, 0).y + loginButton.height + Kirigami.Units.smallSpacing

    property real fontSize: Kirigami.Theme.defaultFont.pointSize

    signal loginRequest(string username, string password)

    onUserSelected: {
        // Don't startLogin() here, because the signal is connected to the
        // Escape key as well, for which it wouldn't make sense to trigger
        // login.
        passwordBox.clear();
        focusFirstVisibleFormControl();
    }

    QQC2.StackView.onActivating: {
        // Controls are not visible yet.
        Qt.callLater(focusFirstVisibleFormControl);
    }

    function focusFirstVisibleFormControl() {
        if (QQC2.StackView.view?.currentItem !== root) return;

        const nextControl = (userNameInput.visible
            ? userNameInput
            : (passwordBox.visible
                ? passwordBox
                : loginButton));
        // Using TabFocusReason, so that the loginButton gets the visual highlight.
        nextControl.forceActiveFocus(Qt.TabFocusReason);
    }

    /*
     * Login has been requested with the following username and password
     * If username field is visible, it will be taken from that, otherwise from the "name" property of the currentIndex
     */
    readonly property bool passwordRequired: root.showUsernamePrompt || !userList.currentItem || userList.currentItem.needsPassword
    readonly property bool canSubmit: PlasmaLogin.Keyboard.ready
        && (showUsernamePrompt ? userNameInput.text.length > 0 : !!userList.selectedUser)
        && (!passwordRequired || passwordBox.text.length > 0)

    function startLogin() {
        if (!canSubmit) return;
        const username = showUsernamePrompt ? userNameInput.text : userList.selectedUser
        const password = passwordBox.text

        footer.enabled = false
        mainStack.enabled = false
        userListComponent.userList.opacity = 0.75

        // This is partly because it looks nicer, but more importantly it
        // works round a Qt bug that can trigger if the app is closed with a
        // TextField focused.
        //
        // See https://bugreports.qt.io/browse/QTBUG-55460
        loginButton.forceActiveFocus();
        loginRequest(username, password);
    }

    PlasmaComponents3.TextField {
        id: userNameInput
        objectName: "loginUsernameField"
        font.pointSize: fontSize + 1
        Layout.fillWidth: true

        text: ""
        visible: showUsernamePrompt
        focus: showUsernamePrompt
        placeholderText: i18nd("plasma_login", "Username")

        onAccepted: {
            if (root.loginScreenUiVisible) {
                passwordBox.forceActiveFocus()
            }
        }
    }

    PasswordRow {
        id: credentials
        fontSize: root.fontSize
        alignWithUsername: root.showUsernamePrompt
        navigateUsers: true
        passwordRequired: root.passwordRequired
        ready: PlasmaLogin.Keyboard.ready
        canSubmit: root.canSubmit
        submitLabel: i18nd("plasma_login", "Log In")
        fingerprintAvailable: PlasmaLogin.Authenticator.fingerprintAvailable
        layoutCode: PlasmaLogin.Keyboard.layouts.length > 1 ? PlasmaLogin.Keyboard.shortCode : ""
        keyboardVisible: PlasmaLogin.Keyboard.virtualKeyboardVisible
        onKeyboardRequested: visible => PlasmaLogin.Keyboard.requestVirtualKeyboard(visible)
        onSubmit: if (root.loginScreenUiVisible) root.startLogin()
        onEscapeRequested: mainStack.currentItem.forceActiveFocus()
        onPreviousUser: root.userList.decrementCurrentIndex()
        onNextUser: root.userList.incrementCurrentIndex()

        Connections {
            target: PlasmaLogin.Authenticator
            function onLoginFailed() {
                passwordBox.selectAll();
                passwordBox.forceActiveFocus();
            }
            function onFingerprintRetry() { credentials.showRetry(); }
        }
    }

    SessionButton {
        Layout.fillWidth: true
    }

    // Synchronise state
    Item {
        id: sync

        readonly property bool isUserList: root.showUserList && !root.showUsernamePrompt

        // Login initial state
        Component.onCompleted: {
            if (sync.isUserList) {
                root.userList.currentIndex = PlasmaLogin.GreeterState.userListIndex;
                passwordBox.text = PlasmaLogin.GreeterState.userListPassword;
            } else {
                userNameInput.text = PlasmaLogin.StateConfig.lastLoggedInUser;
                passwordBox.text = PlasmaLogin.GreeterState.userPromptPassword;
                focusFirstVisibleFormControl();
            }

            passwordBox.showPassword = PlasmaLogin.GreeterState.showPassword;
        }

        // Login -> GreeterState
        Connections {
            target: root.userList

            function onCurrentIndexChanged() {
                if (!sync.isUserList) {
                    return;
                }

                if (PlasmaLogin.GreeterState.userListIndex != root.userList.currentIndex) {
                    PlasmaLogin.GreeterState.userListIndex = root.userList.currentIndex;
                }
            }
        }

        Connections {
            target: userNameInput

            function onTextChanged() {
                if (!sync.isUserList) {
                    if (PlasmaLogin.GreeterState.userPromptUsername != userNameInput.text) {
                        PlasmaLogin.GreeterState.userPromptUsername = userNameInput.text;
                    }
                }
            }
        }

        Connections {
            target: passwordBox

            function onTextChanged() {
                if (sync.isUserList) {
                    if (PlasmaLogin.GreeterState.userListPassword != passwordBox.text) {
                        PlasmaLogin.GreeterState.userListPassword = passwordBox.text;
                    }
                } else {
                    if (PlasmaLogin.GreeterState.userPromptPassword != passwordBox.text) {
                        PlasmaLogin.GreeterState.userPromptPassword = passwordBox.text;
                    }
                }
            }

            function onShowPasswordChanged() {
                if (PlasmaLogin.GreeterState.showPassword != passwordBox.showPassword) {
                    PlasmaLogin.GreeterState.showPassword = passwordBox.showPassword;
                }
            }
        }

        // GreeterState -> Login
        Connections {
            target: PlasmaLogin.GreeterState

            function onUserListIndexChanged() {
                if (!sync.isUserList) {
                    return;
                }

                if (root.userList.currentIndex != PlasmaLogin.GreeterState.userListIndex) {
                    root.userList.currentIndex = PlasmaLogin.GreeterState.userListIndex;
                }
            }

            function onUserListPasswordChanged() {
                if (!sync.isUserList) {
                    return;
                }

                if (passwordBox.text != PlasmaLogin.GreeterState.userListPassword) {
                    passwordBox.text = PlasmaLogin.GreeterState.userListPassword;
                }
            }

            function onUserPromptUsernameChanged() {
                if (sync.isUserList) {
                    return;
                }

                if (userNameInput.text != PlasmaLogin.GreeterState.userPromptUsername) {
                    userNameInput.text = PlasmaLogin.GreeterState.userPromptUsername;
                }
            }

            function onUserPromptPasswordChanged() {
                if (sync.isUserList) {
                    return;
                }

                if (passwordBox.text != PlasmaLogin.GreeterState.userPromptPassword) {
                    passwordBox.text = PlasmaLogin.GreeterState.userPromptPassword;
                }
            }

            function onShowPasswordChanged() {
                if (passwordBox.showPassword != PlasmaLogin.GreeterState.showPassword) {
                    passwordBox.showPassword = PlasmaLogin.GreeterState.showPassword;
                }
            }
        }
    }
}
