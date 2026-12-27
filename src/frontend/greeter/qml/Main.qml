// Modified by FluffNet LLC, 2026-11-16.
// Modified by FluffNet LLC, 2026-10-30.
/*
 * SPDX-FileCopyrightText: Oliver Beard
 * SPDX-FileCopyrightText: David Edmundson
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC2
import org.kde.breeze as BreezeControls
import Qt5Compat.GraphicalEffects

import org.kde.kirigami as Kirigami
import org.kde.breeze.components as BreezeComponents
import org.kde.plasma.private.keyboardindicator as KeyboardIndicator
import org.kde.plasma.workspace.loginlockscreen as LoginLockScreen

import org.kde.plasma.workspace.keyboardlayout as Keyboards
import org.kde.plasma.login as PlasmaLogin

Item {
    id: root
    anchors.fill: parent
    property bool loginDisplay: false
    onLoginDisplayChanged: {
        Qt.callLater(showFailure);
        if (!loginDisplay) failureDialog.close();
        if (loginDisplay) {
            PlasmaLogin.GreeterState.loginWindow = root.Window.window;
            Qt.callLater(root.activateLoginWindow);
        } else {
            if (PlasmaLogin.GreeterState.loginWindow === root.Window.window) {
                PlasmaLogin.GreeterState.loginWindow = null;
            }
            if (PlasmaLogin.GreeterState.activeWindow === root.Window.window) {
                PlasmaLogin.GreeterState.timeoutWindow(root.Window.window);
            }
        }
    }

    // Delayed activation must not access a retired output or reclaim focus
    // after another display has been selected.
    function activateLoginWindow() {
        if (root && root.loginDisplay && root.Window.window) {
            PlasmaLogin.GreeterState.activateWindow(root.Window.window);
        }
    }

    // If we're using software rendering, draw outlines instead of shadows
    // See https://bugs.kde.org/show_bug.cgi?id=398317
    readonly property bool softwareRendering: GraphicsInfo.api === GraphicsInfo.Software

    Kirigami.Theme.colorSet: Kirigami.Theme.Complementary
    Kirigami.Theme.inherit: false
    Binding {
        target: GreeterForeground
        property: "color"
        value: root.Kirigami.Theme.textColor
    }
    LockoutMessage { id: lockout; seconds: PlasmaLogin.Lockout.remaining }
    readonly property string lockoutMessage: lockout.text

    property string notificationMessage
    property bool loginRejected: false
    readonly property string passwordError: loginRejected && !lockoutMessage
        && !PlasmaLogin.Authenticator.failureDetails.length ? i18nd("plasma_login", "Incorrect password") : ""

    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    KeyboardIndicator.KeyState {
        id: capsLockState
        key: Qt.Key_CapsLock
    }

    BreezeComponents.RejectPasswordAnimation {
        id: rejectPasswordAnimation
        target: mainStack
    }

    PlasmaLogin.GreeterEventFilter {
        id: greeterEventFilter
        window: root.Window.window

        onInteraction: PlasmaLogin.GreeterState.pointerActivity()

        onKeyPressed: {
            if (!root.loginDisplay) return;
            // callLater, as otherwise 'enter' key press would arrive after waking
            // and the uiVisible check would pass and a login attempt would be made
            Qt.callLater(root.activateLoginWindow);
        }

        onEscapeKeyPressed: {
            if (!root.loginDisplay) return;
            if (footer.confirming) {
                footer.dismissConfirmation();
                return;
            }
            greeterEventFilter.turnOffScreens();
            if (failureDialog.visible) return;
            PlasmaLogin.GreeterState.timeoutWindow(loginScreenRoot.Window.window);
            if (PlasmaLogin.Keyboard.virtualKeyboardVisible) {
                PlasmaLogin.Keyboard.requestVirtualKeyboard(false);
                Keyboards.KWinVirtualKeyboard.active = false;
            }
            PlasmaLogin.GreeterState.clearPasswords();
        }
    }

    Connections {
        target: PlasmaLogin.GreeterState

        function onSelectedUsernameChanged(): void {
            root.notificationMessage = "";
            root.loginRejected = false;
            notificationResetTimer.stop();
        }

        function onReturnPointerToLoginDisplay(): void {
            if (root.loginDisplay) greeterEventFilter.centerPointer();
        }

        function onScreenOffRequested(): void {
            if (root.loginDisplay) greeterEventFilter.turnOffScreens();
        }
    }

    MouseArea {
        id: loginScreenRoot
        anchors.fill: parent

        acceptedButtons: Qt.AllButtons
        hoverEnabled: true

        property bool uiVisible: root.loginDisplay && PlasmaLogin.GreeterState.activeWindow === Window.window

        cursorShape: PlasmaLogin.GreeterState.activeWindow ? Qt.ArrowCursor : Qt.BlankCursor

        onPressed: {
            PlasmaLogin.GreeterState.dismissMenus();
            PlasmaLogin.GreeterState.pointerActivity();
        }
        // Real pointer events are handled by GreeterEventFilter. Hover-enter
        // caused by hiding the keyboard must not wake the greeter again.

        DropShadow {
            id: clockShadow
            anchors.fill: clock
            source: clock
            visible: !softwareRendering && clock.visible
            radius: 7
            verticalOffset: 0.8
            samples: 15
            spread: 0.2
            color: Qt.rgba(0, 0, 0, 0.7)
            opacity: loginScreenRoot.uiVisible ? 0 : 1
            Behavior on opacity {
                OpacityAnimator {
                    duration: Kirigami.Units.veryLongDuration * 2
                    easing.type: Easing.InOutQuad
                }
            }
        }

        UserClock {
            id: clock
            opacity: PlasmaLogin.Keyboard.localeResolved ? 1 : 0
            dateLocale: PlasmaLogin.Keyboard.dateLocale.length ? Qt.locale(PlasmaLogin.Keyboard.dateLocale) : Qt.locale()
            clockPreference: PlasmaLogin.Settings.clockFormat
            property Item shadow: clockShadow
            visible: y > 0 && Settings.showClock
            anchors.horizontalCenter: parent.horizontalCenter
            y: (userListComponent.userList.y + mainStack.y)/2 - height/2
            Layout.alignment: Qt.AlignBaseline
        }

        QQC2.StackView {
            id: mainStack
            visible: root.loginDisplay
            anchors.left: parent.left
            anchors.right: parent.right

            height: root.height + Kirigami.Units.gridUnit * 3

            hoverEnabled: true

            focus: true

            opacity: loginScreenRoot.uiVisible ? 1 : 0
            Behavior on opacity {
                OpacityAnimator {
                    duration: Kirigami.Units.longDuration
                }
            }

            Connections {
                target: PlasmaLogin.GreeterState

                function onLoginStateChanged() {
                    switch (PlasmaLogin.GreeterState.loginState) {
                        case PlasmaLogin.GreeterState.LoginState.UserList:
                            if (mainStack.depth !== 2) { return; /* already showing user list */ }
                            mainStack.pop();
                            return;
                        case PlasmaLogin.GreeterState.LoginState.UserPrompt:
                            if (mainStack.depth !== 1) { return; /* already showing user prompt */ }
                            mainStack.push(userPromptComponent);
                            return;
                        default:
                            console.warn("Cannot synchronize login state:", PlasmaLogin.GreeterState.loginState);
                    }
                }
            }

            initialItem: Login {
                id: userListComponent
                userListModel: PlasmaLogin.UserModel
                loginScreenUiVisible: loginScreenRoot.uiVisible
                userListCurrentIndex: {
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

                showUserList: !PlasmaLogin.GreeterState.beyondUserLimit

                authenticationError: root.lockoutMessage || root.passwordError
                centerAuthenticationError: root.passwordError.length > 0
                notificationMessage: {
                    const parts = [];
                    if (capsLockState.locked) {
                        parts.push(i18nd("plasma_login", "Caps Lock is on"));
                    }
                    if (PlasmaLogin.Keyboard.error) {
                        parts.push(PlasmaLogin.Keyboard.error);
                    }
                    if (root.notificationMessage && !root.lockoutMessage) {
                        parts.push(root.notificationMessage);
                    }
                    return parts.join(" • ");
                }

                // The shared screen measures its first action even when none are visible.
                actionItems: [Item { visible: false; implicitWidth: 0; implicitHeight: 0 }]


                onLoginRequest: (username, password) => root.handleLoginRequest(username, password)
            }

            readonly property real zoomFactor: 1.5

            popEnter: Transition {
                ScaleAnimator {
                    from: mainStack.zoomFactor
                    to: 1
                    duration: Kirigami.Units.veryLongDuration
                    easing.type: Easing.OutCubic
                }
                OpacityAnimator {
                    from: 0
                    to: 1
                    duration: Kirigami.Units.veryLongDuration
                    easing.type: Easing.OutCubic
                }
            }

            popExit: Transition {
                ScaleAnimator {
                    from: 1
                    to: 1 / mainStack.zoomFactor
                    duration: Kirigami.Units.veryLongDuration
                    easing.type: Easing.OutCubic
                }
                OpacityAnimator {
                    from: 1
                    to: 0
                    duration: Kirigami.Units.veryLongDuration
                    easing.type: Easing.OutCubic
                }
            }

            pushEnter: Transition {
                ScaleAnimator {
                    from: 1 / mainStack.zoomFactor
                    to: 1
                    duration: Kirigami.Units.veryLongDuration
                    easing.type: Easing.OutCubic
                }
                OpacityAnimator {
                    from: 0
                    to: 1
                    duration: Kirigami.Units.veryLongDuration
                    easing.type: Easing.OutCubic
                }
            }

            pushExit: Transition {
                ScaleAnimator {
                    from: 1
                    to: mainStack.zoomFactor
                    duration: Kirigami.Units.veryLongDuration
                    easing.type: Easing.OutCubic
                }
                OpacityAnimator {
                    from: 1
                    to: 0
                    duration: Kirigami.Units.veryLongDuration
                    easing.type: Easing.OutCubic
                }
            }
        }

        Component {
            id: userPromptComponent

            Login {
                showUsernamePrompt: true
                loginScreenUiVisible: loginScreenRoot.uiVisible
                fontSize: Kirigami.Theme.defaultFont.pointSize + 2

                authenticationError: root.lockoutMessage || root.passwordError
                centerAuthenticationError: root.passwordError.length > 0
                notificationMessage: {
                    const parts = [];
                    if (capsLockState.locked) {
                        parts.push(i18nd("plasma_login", "Caps Lock is on"));
                    }
                    if (PlasmaLogin.Keyboard.error) {
                        parts.push(PlasmaLogin.Keyboard.error);
                    }
                    if (root.notificationMessage && !root.lockoutMessage) {
                        parts.push(root.notificationMessage);
                    }
                    return parts.join(" • ");
                }

                // using a model rather than a QObject list to avoid QTBUG-75900
                userListModel: ListModel {
                    ListElement {
                        realName: ""
                        icon: ""
                    }
                    Component.onCompleted: {
                        // as we can't bind inside ListElement
                        setProperty(0, "realName", i18nd("plasma_login", "Type in Username and Password"));
                        setProperty(0, "icon", Qt.resolvedUrl(".face.icon").toString());
                    }
                }

                onLoginRequest: (username, password) => root.handleLoginRequest(username, password)

                // The shared screen measures its first action even when none are visible.
                actionItems: [Item { visible: false; implicitWidth: 0; implicitHeight: 0 }]

            }
        }

        Footer {
            id: footer
            accountNameFont: mainStack.currentItem?.userListCurrentItem?.accountNameFont ?? Kirigami.Theme.defaultFont
            visible: loginScreenRoot.uiVisible

            onSelectUsername: mainStack.currentItem.selectUsername()
            onOskActivated: {
                if (mainStack.currentItem && mainStack.currentItem.mainPasswordBox)
                    mainStack.currentItem.mainPasswordBox.forceActiveFocus();
            }
        }

    }

    FailurePresentation {
        id: failurePresentation
        rawDetails: PlasmaLogin.Authenticator.failureDetails
    }

    BreezeControls.Dialog {
        id: failureDialog
        objectName: "loginFailureDialog"
        Component.onCompleted: greeterEventFilter.ownDialogButtonVisuals(
            standardButton(QQC2.Dialog.Close)?.contentItem ?? null)
        property string incident: ""
        readonly property bool showsMemory: incident.length > 0 && failurePresentation.rawDetails.length === 0
        readonly property var fields: incident.split("/")
        parent: QQC2.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(root.width - 32, 680)
        height: Math.min(root.height - 32, Math.max(230, failureText.implicitHeight + 160))
        padding: Kirigami.Units.largeSpacing
        modal: true
        title: !showsMemory ? i18nd("plasma_login", "Login could not be completed")
            : fields[0] === "wallpaper" ? i18nd("plasma_login", "Login wallpaper memory use")
            : i18nd("plasma_login", "Login screen memory use")
        locale: Qt.locale(Qt.uiLanguage)
        onOpened: standardButton(QQC2.Dialog.Close).text = Qt.binding(() => i18nd("plasma_login", "Close"))
        Binding {
            target: failureDialog.footer
            property: "alignment"
            value: Qt.AlignHCenter
        }
        closePolicy: QQC2.Popup.NoAutoClose
        standardButtons: QQC2.Dialog.Close
        onRejected: {
            if (showsMemory) {
                greeterEventFilter.dismissMemoryIncident(incident);
                incident = "";
            } else {
                PlasmaLogin.Authenticator.dismissFailure();
                Qt.callLater(root.showFailure);
            }
        }
        contentItem: ColumnLayout {
            LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
            LayoutMirroring.childrenInherit: true
            RowLayout {
                Layout.fillWidth: true
                Kirigami.Icon {
                    source: "dialog-error"
                    Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                    Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                    Accessible.name: i18nd("plasma_login", "Error")
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    objectName: "loginFailureSummary"
                    text: {
                        if (!failureDialog.showsMemory)
                            return failurePresentation.summary + "\n" + i18nd("plasma_login", "Close this dialog and try again.");
                        switch (failureDialog.fields[1]) {
                        case "warning": return i18nd("plasma_login", "This component used excessive memory. The warning did not trigger a restart. The login screen is available.");
                        case "restarted": return i18nd("plasma_login", "This component was stopped because of memory exhaustion and restarted. The login screen is available.");
                        default: return i18nd("plasma_login", "This component was stopped because of memory exhaustion. A restart has not been confirmed. The login screen is available.");
                        }
                    }
                    LayoutMirroring.enabled: false
                    horizontalAlignment: Qt.application.layoutDirection === Qt.RightToLeft ? Text.AlignRight : Text.AlignLeft
                    wrapMode: Text.Wrap
                }
            }
            QQC2.Label {
                visible: !failureDialog.showsMemory
                text: i18nd("plasma_login", "Original error details")
                Layout.fillWidth: true
                LayoutMirroring.enabled: false
                horizontalAlignment: Qt.application.layoutDirection === Qt.RightToLeft ? Text.AlignRight : Text.AlignLeft
            }
            QQC2.ScrollView {
                visible: !failureDialog.showsMemory
                Layout.fillWidth: true
                Layout.fillHeight: true
                Flickable {
                    id: failureScroll
                    clip: true
                    contentWidth: width
                    contentHeight: failureText.implicitHeight
                    Kirigami.WheelHandler {
                        target: failureScroll
                        blockTargetWheel: true
                        scrollFlickableTarget: true
                    }
                    QQC2.TextArea {
                        id: failureText
                        objectName: "loginFailureDetails"
                        width: failureScroll.width
                        text: failurePresentation.displayDetails
                        LayoutMirroring.enabled: false
                        textFormat: TextEdit.PlainText
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                    }
                }
            }

        }
    }

    Timer {
        interval: 1500
        repeat: true
        running: root.loginDisplay && root.Window.window && root.Window.window.visible
        onTriggered: {
            const incident = greeterEventFilter.memoryIncident();
            if (failureDialog.incident !== incident) {
                failureDialog.incident = incident;
                root.showFailure();
            }
        }
    }

    function showFailure() {
        if (root.loginDisplay && PlasmaLogin.Authenticator.failureDetails.length > 0) {
            mainStack.opacity = 1;
            footer.opacity = 1;
            mainStack.enabled = true;
            footer.enabled = true;
            PlasmaLogin.GreeterState.activateWindow(root.Window.window);
            footer.dismissConfirmation();
            failureDialog.open();
        } else if (root.loginDisplay && root.Window.window?.visible && failureDialog.showsMemory) {
            footer.dismissConfirmation();
            failureDialog.open();
        } else {
            failureDialog.close();
        }
    }
    Component.onCompleted: Qt.callLater(showFailure)
    Connections {
        target: PlasmaLogin.Authenticator
        function onFailureDetailsChanged() { root.showFailure(); }
    }

    function handleLoginRequest(username, password) {
        root.notificationMessage = "";
        root.loginRejected = false;
        // GreeterState handles updating stateconfig with user/session of successful login
        PlasmaLogin.GreeterState.handleLoginRequest(username, password);
    }

    Connections {
        target: PlasmaLogin.Authenticator

        // e.g. pam_u2f's "cue" asking the user to touch their key. Not auto-cleared
        // like a password rejection is: handleLoginRequest() clears it on the next attempt.
        function onInformationMessage(message) {
            // A reset pending from an earlier failure would clear this one early.
            notificationResetTimer.stop();
            loginRejected = false;
            notificationMessage = message;
        }

        function onLoginFailed() {
            notificationMessage = "";
            loginRejected = !PlasmaLogin.Authenticator.failureDetails.length;
            // Only failures time out; started here rather than on every change.
            notificationResetTimer.start();

            footer.enabled = true;
            mainStack.enabled = true;
            userListComponent.userList.opacity = 1;

            rejectPasswordAnimation.start();
        }

        function onLoginSucceeded() {
            mainStack.opacity = 0;
            footer.enabled = false;
            footer.dismissConfirmation();
            footer.opacity = 0;
        }
    }

    Timer {
        id: notificationResetTimer
        interval: 3000
        onTriggered: loginRejected = false
    }
}
