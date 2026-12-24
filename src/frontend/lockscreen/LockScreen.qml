/*
    Adapted from Plasma Desktop 6.8.4, contents/lockscreen/LockScreenUi.qml.
    SPDX-FileCopyrightText: 2026 FluffNet LLC
    SPDX-FileCopyrightText: 2014 Aleix Pol Gonzalez <aleixpol@blue-systems.com>
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

pragma ComponentBehavior: Bound

import "../../../org.kde.plasma.desktop/contents/lockscreen" as Desktop
import QtQml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Qt5Compat.GraphicalEffects

import org.kde.plasma.components as PlasmaComponents3
import org.kde.plasma.private.accessibility
import org.kde.plasma.workspace.dbus as DBus
import org.kde.plasma.workspace.keyboardlayout as Keyboards
import org.kde.plasma.private.keyboardindicator as Indicators
import org.kde.kirigami as Kirigami
import org.kde.kscreenlocker as ScreenLocker
import org.flufflinux.fllm.locker as Fllm

import org.kde.plasma.private.sessions
import org.kde.breeze.components

Item {
    id: root
    objectName: "fllmLockScreen"
    implicitWidth: 800
    implicitHeight: 600
    // Qt may leave the application LTR when a Qt translation is missing.
    // The UI language still carries the script, including Punjabi Shahmukhi.
    readonly property var uiLocale: Qt.locale(Qt.uiLanguage || Qt.locale().uiLanguages[0])
    LayoutMirroring.enabled: uiLocale.textDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    // KScreenLocker supplies these per view and owns the PAM conversation.
    property bool viewVisible: false
    property bool locked: false
    property bool expectingPrompt: true
    property bool showPrompt: false
    property bool passwordInputVisible: true
    property bool fingerprintPrompt: false
    property bool passwordSubmitted: false
    property string notification
    property string failure
    readonly property bool softwareRendering: GraphicsInfo.api === GraphicsInfo.Software

    // The PAM backend is shared by all outputs. Keep one renewal timer even
    // when the controls fade or Escape hides them. Never claim another seat's
    // reader from an inactive session. Without logind, retain interactive use.
    property bool suspending: false
    readonly property bool primaryView: Qt.application.screens.length <= 1
                                        || Screen.name === Qt.application.screens[0].name
    readonly property bool sessionInactive: loginSession.properties.Active === false
    readonly property bool canAuthenticate: locked && viewVisible && !suspending
                                           && !sessionInactive && !authenticator.unlocked

    DBus.Properties {
        id: loginSession
        busType: DBus.BusType.System
        service: "org.freedesktop.login1"
        iface: "org.freedesktop.login1.Session"

        // PropertiesChanged uses the canonical path, not the /session/auto alias.
        Component.onCompleted: DBus.SystemBus.asyncCall({
            service: service, path: "/org/freedesktop/login1",
            iface: "org.freedesktop.login1.Manager", member: "GetSession", arguments: ["auto"]
        }, reply => { loginSession.path = String(reply.value); }, () => {})
    }

    // Match the login screen's refresh interval. A locked session is always
    // signed in, even when logind cannot provide the account name.
    readonly property string loginName: loginSession.properties.Name ?? ""
    property bool remoteConnected: false
    function updateConnectionStatus() {
        remoteConnected = Fllm.LockSession.remoteConnected(loginName);
    }
    Timer {
        interval: 3000
        repeat: true
        triggeredOnStart: true
        running: root.viewVisible && !root.suspending && root.loginName.length > 0
        onTriggered: root.updateConnectionStatus()
    }

    function pauseAuthentication() {
        root.clearPassword();
        root.fingerprintPrompt = false;
        root.passwordSubmitted = false;
        lockScreenRoot.uiVisible = false;
        if (root.primaryView) authenticator.stopAuthenticating();
    }

    onSessionInactiveChanged: if (sessionInactive) pauseAuthentication()

    function clearPassword() {
        Desktop.PasswordSync.password = "";
        credentials.field.showPassword = false;
        credentials.field.forceActiveFocus();
    }

    function submit() {
        if (!root.canAuthenticate || !lockScreenRoot.uiVisible || !credentials.canSubmit) return;
        root.failure = "";
        root.notification = "";
        root.passwordSubmitted = authenticator.authenticator === ScreenLocker.Authenticators.Authenticator.Regular
                                 && !root.showPrompt;
        authenticator.respond(credentials.field.text);
        root.clearPassword();
    }

    function handleMessage(msg) {
        if (!msg) {
            return;
        }
        if (!root.notification) {
            root.notification = msg;
        } else if (root.notification.includes(msg)) {
            mainBlock.playHighlightAnimation();
        } else {
            root.notification += "\n" + msg
        }
        lockScreenRoot.uiVisible = true
    }

    Kirigami.Theme.inherit: false
    Kirigami.Theme.colorSet: Kirigami.Theme.Complementary
    Binding { target: GreeterForeground; property: "color"; value: root.Kirigami.Theme.textColor }

    Connections {
        target: authenticator
        function onFailed(kind) {
            if (kind & ScreenLocker.Authenticator.Fingerprint) {
                root.fingerprintPrompt = false;
                return;
            }
            if (kind !== ScreenLocker.Authenticator.None || !root.canAuthenticate || !lockScreenRoot.uiVisible) {
                return;
            }
            // Preserve specific PAM feedback, including account restrictions.
            // A generic rejection is only a password error for a submitted password.
            root.failure = root.notification ? "" : root.passwordSubmitted
                ? i18nd("plasma_login", "Incorrect password")
                : i18nd("plasma_login", "Authentication or account validation failed.");
            root.passwordSubmitted = false;
            root.clearPassword();
            authenticator.startAuthenticating();
            notificationRemoveTimer.restart();
            rejectPasswordAnimation.start();
        }

        function onSucceeded() {
            if (!authenticator.unlocked) return;
            authenticator.stopAuthenticating();
            root.clearPassword();
            // Keep Plasma's explicit confirmation for passwordless accounts.
            if (!root.expectingPrompt || authenticator.hadPrompt) {
                Qt.quit();
            } else {
                lockScreenRoot.uiVisible = true;
                mainStack.replace(null, confirmUnlock, {}, StackView.Immediate);
                mainStack.forceActiveFocus();
            }
        }

        // Plasma can report the fingerprint capability before pam_fprintd
        // knows if this user has prints. Wait for the actual scan prompt.
        function onNoninteractiveInfo(kind, worker) {
            if (kind & ScreenLocker.Authenticator.Fingerprint) {
                // The first scan prompt may arrive before the first frame.
                root.fingerprintPrompt = !root.suspending && !root.sessionInactive;
            } else {
                root.handleMessage(worker.infoMessage);
            }
        }

        function onNoninteractiveError(kind, worker) {
            if (kind & ScreenLocker.Authenticator.Fingerprint) {
                if (!root.fingerprintPrompt || !root.canAuthenticate) return;
                if (root.Window.window?.active) lockScreenRoot.uiVisible = true;
                if (lockScreenRoot.uiVisible) credentials.showRetry();
            } else {
                root.handleMessage(worker.errorMessage);
            }
        }

        function onInfoMessageChanged() {
            root.handleMessage(authenticator.infoMessage);
        }

        function onErrorMessageChanged() {
            root.handleMessage(authenticator.errorMessage);
        }

        function onPromptChanged() {
            root.handleMessage(authenticator.prompt);
        }
        function onPromptForSecretChanged() {
            credentials.field.showPassword = false;
            credentials.field.forceActiveFocus();
            if (root.showPrompt) {
                root.handleMessage(authenticator.promptForSecret);
            }
        }
    }

    Keyboards.KeyboardLayout { id: keyboard }
    SessionManagement {
        id: sessionManagement
    }

    AccessibilityStatus {
        id: accessibilityStatus
    }

    Indicators.KeyState {
        id: capsLockState
        key: Qt.Key_CapsLock
    }

    Connections {
        target: sessionManagement
        function onAboutToSuspend() {
            root.suspending = true;
            root.pauseAuthentication();
        }
        function onResumingFromSuspend() {
            root.suspending = false;
        }
    }

    RejectPasswordAnimation {
        id: rejectPasswordAnimation
        target: mainBlock
    }

    MouseArea {
        id: lockScreenRoot

        property bool uiVisible: false
        property bool seenPositionChange: false
        readonly property bool blockUI: layoutIndicator.menu.opened || powerMenu.opened
                                        || Keyboards.KWinVirtualKeyboard.visible
                                        || (containsMouse && credentials.field.text.length > 0)

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: uiVisible ? Qt.ArrowCursor : Qt.BlankCursor
        drag.filterChildren: true
        onPressed: uiVisible = true;
        onPositionChanged: {
            if (seenPositionChange) uiVisible = true;
            seenPositionChange = true;
        }
        onUiVisibleChanged: {
            fadeoutTimer.stop();
            if (uiVisible) {
                Window.window.requestActivate();
                if (!blockUI) fadeoutTimer.restart();
                if (root.canAuthenticate && loginSession.properties.Active === true) authenticator.startAuthenticating();
            } else {
                credentials.field.showPassword = false;
                layoutIndicator.menu.close();
                powerMenu.close();
                root.passwordSubmitted = false;
                if (loginSession.properties.Active === undefined) {
                    root.fingerprintPrompt = false;
                    authenticator.stopAuthenticating();
                }
            }
        }

        // Let KScreenLocker renew expired authentication transactions.
        Timer {
            interval: 1000
            objectName: "lockAuthenticationRenewal"
            running: root.canAuthenticate && (loginSession.properties.Active === true
                ? root.primaryView : lockScreenRoot.uiVisible)
            triggeredOnStart: true
            repeat: true
            onTriggered: authenticator.startAuthenticating()
        }

        onBlockUIChanged: {
            if (blockUI) {
                fadeoutTimer.stop();
            } else if (uiVisible) {
                fadeoutTimer.restart();
            }
        }
        ScreenLocker.ActiveScreenMonitor {
            id: activeScreenMonitor
            lockscreenState: ScreenLocker.LockscreenState
            window: lockScreenRoot.Window.window
            onActiveChanged: {
                if (!active) {
                    lockScreenRoot.uiVisible = false;
                }
            }
        }
        Keys.onEscapePressed: {
            // If the escape key is pressed, kscreenlocker will turn off the screen.
            // We do not want to show the password prompt in this case.
            if (uiVisible) {
                uiVisible = false;
                if (Keyboards.KWinVirtualKeyboard.visible) {
                    Keyboards.KWinVirtualKeyboard.active = false;
                }
                root.clearPassword();
            }
        }
        Keys.onPressed: event => {
            uiVisible = true;
            event.accepted = false;
        }
        Timer {
            id: fadeoutTimer
            interval: 10000
            onTriggered: {
                if (!lockScreenRoot.blockUI) {
                    root.clearPassword();
                    lockScreenRoot.uiVisible = false;
                }
            }
        }
        Timer {
            id: notificationRemoveTimer
            interval: 3000
            onTriggered: {
                root.notification = "";
                root.failure = "";
            }
        }

        PropertyAnimation {
            id: launchAnimation
            target: lockScreenRoot
            property: "opacity"
            from: 0
            to: 1
            duration: Kirigami.Units.veryLongDuration * 2
        }

        Component.onCompleted: launchAnimation.start();

        WallpaperFader {
            anchors.fill: parent
            state: lockScreenRoot.uiVisible ? "on" : "off"
            mainStack: mainStack
            footer: footer
            clock: clock
            alwaysShowClock: config.alwaysShowClock && !config.hideClockWhenIdle

            Component.onCompleted: source = wallpaper
        }

        DropShadow {
            id: clockShadow
            anchors.fill: clock
            source: clock
            visible: !root.softwareRendering && config.alwaysShowClock
            radius: 7
            verticalOffset: 0.8
            samples: 15
            spread: 0.2
            color : Qt.rgba(0, 0, 0, 0.7)
            opacity: lockScreenRoot.uiVisible ? 0 : 1
            Behavior on opacity {
                OpacityAnimator {
                    duration: Kirigami.Units.veryLongDuration * 2
                    easing.type: Easing.InOutQuad
                }
            }
        }

        UserClock {
            id: clock
            property Item shadow: clockShadow
            visible: y > 0 && config.alwaysShowClock
            anchors.horizontalCenter: parent.horizontalCenter
            y: (mainBlock.userList.y + mainStack.y)/2 - height/2
            Layout.alignment: Qt.AlignBaseline
        }

        ListModel {
            id: users

            Component.onCompleted: {
                users.append({
                    name: kscreenlocker_userName,
                    realName: kscreenlocker_userName,
                    icon: kscreenlocker_userImage !== ""
                          ? "file://" + kscreenlocker_userImage.split("/").map(encodeURIComponent).join("/")
                          : "",
                })
            }
        }

        // Keep passwordless confirmation in the same translation domain.
        Component {
            id: confirmUnlock
            SessionManagementScreen {
                focus: true
                userListModel: users
                PlasmaComponents3.Button {
                    focus: true
                    text: i18nd("plasma_login", "Unlock")
                    icon.name: "unlock"
                    onClicked: if (authenticator.unlocked) Qt.quit()
                    Keys.onEnterPressed: clicked()
                    Keys.onReturnPressed: clicked()
                }
            }
        }

        StackView {
            id: mainStack
            anchors {
                left: parent.left
                right: parent.right
            }
            height: lockScreenRoot.height + Kirigami.Units.gridUnit * 3
            focus: true

            // this isn't implicit, otherwise items still get processed for the scenegraph
            visible: opacity > 0

            initialItem: LoginScreen {
                id: mainBlock
                fontSize: Kirigami.Theme.defaultFont.pointSize
                userListModel: users
                reserveConnectionStatus: true
                onUserSelected: credentials.field.forceActiveFocus()

                userList.delegate: Component {
                    ProfileDelegate {
                        required property string realName
                        required property string icon
                        avatarPath: icon
                        iconSource: Qt.resolvedUrl("avatar.svg")
                        name: realName
                        userName: root.loginName || realName
                        connectionState: root.remoteConnected ? 2 : 1
                        fontSize: mainBlock.fontSize
                        width: mainBlock.userList.userItemWidth
                        height: mainBlock.userList.userItemHeight
                        constrainText: false
                        isCurrent: true
                        onClicked: mainBlock.userSelected()
                    }
                }

                authenticationTypeItem: RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.fillWidth: true
                    visible: authenticationTypeRepeater.count > 1

                    Repeater {
                        id: authenticationTypeRepeater
                        model: ScreenLocker.AuthenticatorModel

                        delegate: PlasmaComponents3.Button {
                            required property int type
                            required property string iconName
                            required property bool passwordField
                            required property bool expectingPrompt
                            required property string tooltip
                            required property bool showPrompt
                            required property bool functional

                            onFunctionalChanged: {
                                if (!checked) return;
                                if (functional) {
                                    updateMethod();
                                    return;
                                }
                                root.notification = ""
                                root.passwordInputVisible = false
                                root.handleMessage(i18nd("plasma_login", "Authentication method unavailable"));
                            }

                            enabled: functional
                            icon.name: iconName
                            icon.color: functional ? undefined : Kirigami.Theme.negativeTextColor
                            checked: authenticator.authenticator === type
                            onClicked: {
                                if (!functional || checked) return;
                                root.clearPassword();
                                authenticator.authenticator = type;
                            }

                            // All outputs share a single PAM backend.
                            function updateMethod() {
                                if (!checked) return;
                                root.failure = "";
                                root.passwordSubmitted = false;
                                root.notification = "";
                                root.passwordInputVisible = functional && passwordField;
                                root.expectingPrompt = expectingPrompt;
                                root.showPrompt = showPrompt;
                            }
                            onCheckedChanged: updateMethod()

                            PlasmaComponents3.ToolTip.text: tooltip
                            PlasmaComponents3.ToolTip.delay: Kirigami.Units.toolTipDelay
                            PlasmaComponents3.ToolTip.visible: hovered

                            Component.onCompleted: updateMethod()
                        }
                    }
                }

                notificationMessage: {
                    const parts = [];
                    if (capsLockState.locked) {
                        parts.push(i18nd("plasma_login", "Caps Lock is on"));
                    }
                    if (accessibilityStatus.slowKeysEnabled) {
                        parts.push(i18nd("plasma_login", "Slow Keys are enabled"));
                    }
                    if (root.notification) {
                        parts.push(root.notification);
                    }
                    return parts.join("\n");
                }

                PasswordRow {
                    id: credentials
                    visible: root.passwordInputVisible
                    submitLabel: i18nd("plasma_login", "Unlock")
                    canSubmit: visible && field.text.length > 0 && !authenticator.unlocked && !authenticator.busy
                               && !authenticator.inPasswordDelay
                    fingerprintAvailable: root.fingerprintPrompt
                    layoutCode: keyboard.layoutsList.length > 1
                                ? (keyboard.layoutsList[keyboard.layout]?.shortName ?? "").toUpperCase() : ""
                    authenticationError: root.failure
                    centerAuthenticationError: true
                    onSubmit: root.submit()

                    // KScreenLocker creates one view per output. Only edits from
                    // the focused view should write the shared value.
                    Binding { target: credentials.field; property: "text"; value: Desktop.PasswordSync.password }
                    Binding { target: credentials.field; property: "cursorVisible"; value: lockScreenRoot.uiVisible && credentials.field.activeFocus }
                    Connections {
                        target: credentials.field
                        function onTextEdited() {
                            Desktop.PasswordSync.password = credentials.field.text;
                            root.failure = "";
                            lockScreenRoot.uiVisible = true;
                        }
                    }
                }

                actionItems: [Item { visible: false; implicitWidth: 0; implicitHeight: 0 }]

                Loader {
                    Layout.topMargin: Kirigami.Units.smallSpacing // some distance to the password field
                    Layout.fillWidth: true
                    Layout.preferredHeight: item ? item.implicitHeight : 0
                    active: config.showMediaControls
                    source: "../../../org.kde.plasma.desktop/contents/lockscreen/MediaControls.qml"
                }
            }
        }

        Loader {
            z: 2
            active: root.viewVisible
            source: "../../../org.kde.plasma.desktop/contents/lockscreen/LockOsd.qml"
            anchors {
                horizontalCenter: parent.horizontalCenter
                bottom: parent.bottom
                bottomMargin: Kirigami.Units.gridUnit
            }
        }

        RowLayout {
            id: footer
            visible: opacity > 0
            enabled: lockScreenRoot.uiVisible
            anchors {
                bottom: parent.bottom
                left: parent.left
                right: parent.right
                margins: Kirigami.Units.largeSpacing
            }

            KeyboardIndicator {
                id: layoutIndicator
                layouts: Array.from(keyboard.layoutsList, (layout, i) => ({ id: String(i), name: layout.longName }))
                activeIndex: keyboard.layout
                rtl: root.LayoutMirroring.enabled
                label: i18nd("plasma_login", "Keyboard layout")
                uiScale: Math.min(1, root.width / 420)
                popupAvailableWidth: root.width
                popupAvailableHeight: Math.max(0, footer.y - 12)
                popupHorizontalOffset: Math.max(-x, Math.min(rtl ? width - menu.width : 0, footer.width - x - menu.width))
                onLayoutRequested: id => keyboard.layout = Number(id)
                onRestoreTypingFocus: credentials.field.forceActiveFocus()
            }

            Item {
                Layout.fillWidth: true
            }

            Battery {}

            PlasmaComponents3.Button {
                id: powerButton
                flat: true
                visible: sessionManagement.canSuspend || sessionManagement.canHibernate || sessionManagement.canSwitchUser
                icon.name: "system-shutdown"
                icon.width: Kirigami.Units.iconSizes.medium
                icon.height: Kirigami.Units.iconSizes.medium
                Accessible.name: i18nd("plasma_login", "Power options")
                Layout.preferredWidth: layoutIndicator.implicitHeight
                Layout.preferredHeight: layoutIndicator.implicitHeight
                onClicked: powerMenu.opened ? powerMenu.close() : powerMenu.open()
                ToolTip.text: Accessible.name
                ToolTip.visible: hovered && !powerMenu.opened
                ToolTip.delay: 500

                // Restrict actions to those Plasma offers on a locked desktop.
                PlasmaComponents3.Menu {
                    id: powerMenu
                    parent: powerButton
                    popupType: Popup.Item
                    y: -height - Kirigami.Units.smallSpacing
                    x: Math.max(-powerButton.x, Math.min(0, footer.width - powerButton.x - width))
                    onClosed: credentials.field.forceActiveFocus()

                    PlasmaComponents3.MenuItem {
                        text: i18ndc("plasma_login", "Suspend to RAM", "Sleep")
                        icon.name: "system-suspend"
                        visible: sessionManagement.canSuspend
                        height: visible ? implicitHeight : 0
                        onTriggered: {
                            root.clearPassword();
                            sessionManagement.suspend();
                        }
                    }
                    PlasmaComponents3.MenuItem {
                        text: i18ndc("plasma_login", "Suspend to disk", "Hibernate")
                        icon.name: "system-hibernate"
                        visible: sessionManagement.canHibernate
                        height: visible ? implicitHeight : 0
                        onTriggered: {
                            root.clearPassword();
                            sessionManagement.hibernate();
                        }
                    }
                    PlasmaComponents3.MenuItem {
                        text: i18nd("plasma_login", "Switch User")
                        icon.name: "system-switch-user"
                        visible: sessionManagement.canSwitchUser
                        height: visible ? implicitHeight : 0
                        onTriggered: {
                            root.clearPassword();
                            lockScreenRoot.uiVisible = false;
                            sessionManagement.switchUser();
                        }
                    }
                }
            }
        }
    }
}
