/*
    Adapted from Plasma Desktop 6.8.4, contents/lockscreen/LockScreenUi.qml.
    SPDX-FileCopyrightText: 2026 FluffNet LLC
    SPDX-FileCopyrightText: 2014 Aleix Pol Gonzalez <aleixpol@blue-systems.com>
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

pragma ComponentBehavior: Bound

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

    readonly property font accountNameFont: mainBlock?.userListCurrentItem?.accountNameFont ?? Kirigami.Theme.defaultFont

    component SessionAction: PlasmaComponents3.Button {
        id: actionButton
        flat: true
        Accessible.name: text
        Layout.fillWidth: true
        Layout.minimumHeight: Kirigami.Units.gridUnit * 2.5
        leftPadding: Kirigami.Units.largeSpacing
        rightPadding: Kirigami.Units.largeSpacing
        contentItem: RowLayout {
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            spacing: Kirigami.Units.largeSpacing
            Text {
                objectName: "sessionActionLabel"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: actionButton.text
                textFormat: Text.PlainText
                LayoutMirroring.enabled: false
                horizontalAlignment: root.LayoutMirroring.enabled ? Text.AlignLeft : Text.AlignRight
                wrapMode: Text.Wrap
                // Match the username without inheriting its keyboard focus underline.
                font.family: root.accountNameFont.family
                font.pointSize: root.accountNameFont.pointSize
                font.weight: root.accountNameFont.weight
                color: GreeterForeground.color
                style: Text.Raised
                styleColor: Qt.rgba(0, 0, 0, 0.45)
            }
            Kirigami.Icon {
                objectName: "sessionActionIcon"
                Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                source: actionButton.icon.name
                isMask: true
                color: GreeterForeground.color
            }
        }
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
    }

    // KScreenLocker supplies these per view and owns the PAM conversation.
    property bool viewVisible: false
    property bool locked: false
    property bool expectingPrompt: true
    property bool showPrompt: false
    property bool passwordInputVisible: true
    property string notification
    property string failure
    LockoutMessage {
        id: lockout
        seconds: LockAttempt.remaining
        onTextChanged: if (text) root.failure = ""
    }
    readonly property bool softwareRendering: GraphicsInfo.api === GraphicsInfo.Software

    // The PAM backend is shared by all outputs. Keep one renewal timer even
    // when the controls fade or Escape hides them. Never claim another seat's
    // reader from an inactive session. Without logind, retain interactive use.
    property bool suspending: false
    // Screen.name can report Qt's default before this view joins its window.
    readonly property bool primaryView: !!Window.window && Screen.name === LockAttempt.primaryOutput
    onViewVisibleChanged: if (viewVisible) lockScreenRoot.updatePrimary()
    readonly property bool sessionInactive: loginSession.properties.Active === false
    // FNRDP leaves the physical seat on the greeter. The marker allows the
    // visible locker to request a PAM prompt, never to authorize an unlock.
    readonly property bool canAuthenticate: primaryView && locked && viewVisible && !suspending
                                           && (!sessionInactive || remoteConnected) && !authenticator.unlocked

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
        running: root.primaryView && root.viewVisible && !root.suspending && root.loginName.length > 0
        onTriggered: root.updateConnectionStatus()
    }

    function pauseAuthentication() {
        if (!root.primaryView) return;
        root.clearPassword();
        LockAttempt.fingerprintPrompt = false;
        LockAttempt.reset();
        LockAttempt.controlsVisible = false;
        authenticator.stopAuthenticating();
    }

    onSessionInactiveChanged: if (sessionInactive) pauseAuthentication()
    onRemoteConnectedChanged: if (!remoteConnected && sessionInactive) pauseAuthentication()

    function clearPassword() {
        LockAttempt.passwordText = "";
        credentials.field.showPassword = false;
        credentials.field.forceActiveFocus();
    }

    function submit() {
        if (root.sessionInactive) root.updateConnectionStatus();
        // KDE's delay flag can clear after the next prompt without notifying
        // the QML binding. Read it live instead of latching the button off.
        if (!root.canAuthenticate || !lockScreenRoot.uiVisible || !credentials.canSubmit
            || authenticator.inPasswordDelay) return;
        // KDE clears its pending prompt on respond(), but busy may stay false
        // for the entire PAM failure delay. Close the input gap synchronously.
        LockAttempt.promptReady = false;
        LockAttempt.password = authenticator.authenticator === ScreenLocker.Authenticators.Authenticator.Regular
                               && !root.showPrompt;
        LockAttempt.pending = true;
        authenticator.respond(credentials.field.text);
        root.clearPassword();
    }

    Connections {
        target: LockAttempt
        function onReturnPointerToPrimary() {
            if (root.primaryView) windowInput.centerPointer();
        }
        function onPendingChanged() {
            if (!LockAttempt.pending) return;
            notificationRemoveTimer.stop();
            root.failure = "";
            root.notification = "";
        }
    }

    function showRejection() {
        if (!root.canAuthenticate || !lockScreenRoot.uiVisible) return;
        if (!root.notification && !lockout.text) {
            root.failure = LockAttempt.password
                ? i18nd("plasma_login", "Incorrect password")
                : i18nd("plasma_login", "Authentication or account validation failed.");
        }
        rejectPasswordAnimation.start();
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
        LockAttempt.activity()
    }

    Kirigami.Theme.inherit: false
    Kirigami.Theme.colorSet: Kirigami.Theme.Complementary
    Binding { target: GreeterForeground; property: "color"; value: root.Kirigami.Theme.textColor }

    Connections {
        target: authenticator
        enabled: root.primaryView
        function onLoginFailedDelayStarted(kind) {
            // The user can type the next password while PAM delays its reply.
            // Only a fresh prompt can accept another submission.
            if (kind === ScreenLocker.Authenticator.None && LockAttempt.pending && LockAttempt.password) {
                LockAttempt.rejected = true;
                LockAttempt.refresh();
                root.showRejection();
            }
        }
        function onFailed(kind, worker) {
            if (kind & ScreenLocker.Authenticator.Fingerprint) {
                LockAttempt.fingerprintPrompt = false;
                return;
            }
            if (kind !== ScreenLocker.Authenticator.None) return;
            LockAttempt.refresh();
            LockAttempt.pending = false;
            if (!root.canAuthenticate || !lockScreenRoot.uiVisible) return;
            if (worker && !worker.available) {
                root.failure = "";
                root.handleMessage(i18nd("plasma_login", "Authentication method unavailable"));
                return;
            }
            // Some stacks only report the final failure. If we already
            // showed it, the field now belongs to the next attempt.
            if (!LockAttempt.rejected) {
                if (!lockout.text) root.showRejection();
                root.clearPassword();
            }
            authenticator.startAuthenticating();
            notificationRemoveTimer.restart();
        }

        function onSucceeded() {
            if (!authenticator.unlocked) return;
            LockAttempt.reset();
            authenticator.stopAuthenticating();
            root.clearPassword();
            // Keep Plasma's explicit confirmation for passwordless accounts.
            if (!root.expectingPrompt || authenticator.hadPrompt) {
                Qt.quit();
            } else {
                LockAttempt.activity();
                mainStack.replace(null, confirmUnlock, {}, StackView.Immediate);
                mainStack.forceActiveFocus();
            }
        }

        // Plasma can report the fingerprint capability before pam_fprintd
        // knows if this user has prints. Wait for the actual scan prompt.
        function onNoninteractiveInfo(kind, worker) {
            if (kind & ScreenLocker.Authenticator.Fingerprint) {
                // KScreenLocker starts both workers together. A remote
                // password prompt must not keep the physical reader active.
                if (root.sessionInactive) {
                    worker?.cancel();
                    return;
                }
                // The first scan prompt may arrive before the first frame.
                LockAttempt.fingerprintPrompt = !root.suspending && !root.sessionInactive;
            } else {
                root.handleMessage(worker.infoMessage);
            }
        }

        function onNoninteractiveError(kind, worker) {
            if (kind & ScreenLocker.Authenticator.Fingerprint) {
                if (!LockAttempt.fingerprintPrompt || !root.canAuthenticate) return;
                LockAttempt.activity();
                if (lockScreenRoot.uiVisible) credentials.showRetry();
            } else {
                root.handleMessage(worker.errorMessage);
            }
        }

        function onInfoMessageChanged() {
            root.handleMessage(authenticator.infoMessage);
        }

        function onErrorMessageChanged() {
            if (authenticator.errorMessage) root.failure = "";
            root.handleMessage(authenticator.errorMessage);
        }

        function onAuthenticatorChanged() { LockAttempt.reset(); }
        function onPromptChanged() {
            LockAttempt.reset(true);
            root.handleMessage(authenticator.prompt);
        }
        function onPromptForSecretChanged() {
            LockAttempt.reset(true);
            credentials.field.showPassword = false;
            credentials.field.forceActiveFocus();
            if (root.showPrompt) {
                root.handleMessage(authenticator.promptForSecret);
            }
        }
    }

    Keyboards.KeyboardLayout { id: keyboard }
    // The panel is a separate Wayland surface. Its taps and hover events
    // count as activity, but a late signal must never wake or move the cursor.
    DBus.SignalWatcher {
        objectName: "lockKeyboardActivity"
        busType: DBus.BusType.Session
        service: "org.flufflinux.LockKeyboard"
        path: "/LockKeyboard"
        iface: "org.flufflinux.LockKeyboard1"
        function dbusUserActivity() {
            if (root.locked && root.viewVisible && !root.suspending
                && lockScreenRoot.uiVisible && credentials.keyboardVisible)
                LockAttempt.activity();
        }
    }

    // The lock screen's own list contains only the session owner. Use the
    // greeter's eligible accounts to decide whether there is a choice.
    readonly property bool showSwitchUser: sessionManagement.canSwitchUser && Fllm.LockSession.loginUserCount > 1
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
            LockAttempt.refresh();
        }
    }

    // Breeze's full rejection animation disables its target. Apply only
    // the motion so the field keeps focus and accepts the very first key.
    RejectPasswordPathAnimation {
        id: rejectPasswordAnimation
        target: Item { id: shakeOffset }
    }

    // Observe each window before its controls consume pointer and key events.
    // Hover changes caused by a fading item are not user activity.
    Fllm.WindowInput {
        id: windowInput
        window: root.Window.window
        onInteraction: if (!root.suspending) LockAttempt.activity(true)
        onKeyPressed: if (!root.suspending) LockAttempt.activity()
    }

    // KScreenLocker keeps a secure surface and its own wallpaper on every
    // output. A secondary window can receive keyboard focus under Wayland.
    // Wake the primary first and forward the original key to its input.
    MouseArea {
        id: wallpaperInput
        anchors.fill: parent
        visible: !root.primaryView
        focus: visible
        hoverEnabled: true
        cursorShape: LockAttempt.controlsVisible ? Qt.ArrowCursor : Qt.BlankCursor
        Keys.forwardTo: visible && LockAttempt.primarySurface
            ? [LockAttempt.primarySurface, LockAttempt.primarySurface.keyTarget] : []
        onVisibleChanged: if (visible) forceActiveFocus()
    }

    MouseArea {
        id: lockScreenRoot

        visible: root.primaryView
        readonly property bool uiVisible: root.primaryView && LockAttempt.controlsVisible
        readonly property Item keyTarget: mainStack.currentItem === mainBlock ? credentials.field : mainStack

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: uiVisible ? Qt.ArrowCursor : Qt.BlankCursor
        drag.filterChildren: true
        onUiVisibleChanged: {
            if (uiVisible) {
                if (root.sessionInactive) root.updateConnectionStatus();
                LockAttempt.refresh();
                Window.window?.requestActivate();
                if (root.canAuthenticate && loginSession.properties.Active === true) authenticator.startAuthenticating();
            } else {
                credentials.field.showPassword = false;
                layoutIndicator.menu.close();
                if (root.primaryView && Keyboards.KWinVirtualKeyboard.visible)
                    Keyboards.KWinVirtualKeyboard.active = false;
                if (root.primaryView && loginSession.properties.Active !== true) {
                    LockAttempt.reset();
                    LockAttempt.fingerprintPrompt = false;
                    authenticator.stopAuthenticating();
                }
            }
        }

        // Let KScreenLocker renew expired authentication transactions.
        Timer {
            interval: 1000
            objectName: "lockAuthenticationRenewal"
            running: root.canAuthenticate && (loginSession.properties.Active === true || lockScreenRoot.uiVisible)
            triggeredOnStart: true
            repeat: true
            onTriggered: {
                if (root.sessionInactive && (LockAttempt.promptReady || LockAttempt.pending)) return;
                authenticator.startAuthenticating();
            }
        }

        function updatePrimary() {
            if (visible && root.viewVisible) {
                LockAttempt.primarySurface = lockScreenRoot;
                credentials.field.forceActiveFocus();
            } else if (LockAttempt.primarySurface === lockScreenRoot) {
                LockAttempt.primarySurface = null;
            }
        }
        onVisibleChanged: updatePrimary()
        Keys.onEscapePressed: {
            // If the escape key is pressed, kscreenlocker will turn off the screen.
            // We do not want to show the password prompt in this case.
            if (uiVisible) {
                LockAttempt.controlsVisible = false;
                root.clearPassword();
            }
        }
        Keys.onPressed: event => {
            LockAttempt.activity();
            event.accepted = false;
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

        Component.onCompleted: {
            updatePrimary();
            launchAnimation.start();
        }

        WallpaperFader {
            id: unlockFader
            anchors.fill: parent
            state: lockScreenRoot.uiVisible ? "on" : "off"
            mainStack: mainStack
            footer: footer
            clock: clock
            alwaysShowClock: config.alwaysShowClock && (!config.hideClockWhenIdle || LockAttempt.controlsVisible)

            // The shared QML context publishes a different wallpaper for each
            // new window. Capture ours once, even if this view starts secondary.
            property Item viewWallpaper
            Component.onCompleted: viewWallpaper = wallpaper
            source: root.primaryView ? viewWallpaper : null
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
            visible: lockScreenRoot.uiVisible || opacity > 0

            initialItem: LoginScreen {
                id: mainBlock
                transform: Translate { x: shakeOffset.x }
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
                        fontSize: mainBlock.userList.fontSize
                        width: mainBlock.userList.userItemWidth
                        height: mainBlock.userList.userItemHeight
                        constrainText: false
                        isCurrent: true
                        onClicked: mainBlock.userSelected()
                    }
                }

                showAuthenticationTypes: authenticationTypeRepeater.count > 1
                authenticationTypeItem: RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.fillWidth: true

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
                    if (root.notification && !lockout.text) {
                        parts.push(root.notification);
                    }
                    return parts.join("\n");
                }

                PasswordRow {
                    id: credentials
                    objectName: "lockCredentials"
                    visible: root.passwordInputVisible
                    submitLabel: i18nd("plasma_login", "Unlock")
                    checking: LockAttempt.pending && !LockAttempt.rejected
                    canSubmit: visible && root.canAuthenticate && LockAttempt.promptReady && !LockAttempt.pending && field.text.length > 0
                               && !authenticator.unlocked && !authenticator.busy
                    fingerprintAvailable: LockAttempt.fingerprintPrompt
                    layoutCode: keyboard.layoutsList.length > 1
                                ? (keyboard.layoutsList[keyboard.layout]?.shortName ?? "").toUpperCase() : ""
                    authenticationError: lockout.text || root.failure
                    centerAuthenticationError: !lockout.text
                    onSubmit: root.submit()

                    // Preserve input across a primary change without populating
                    // hidden fields on the other outputs.
                    Binding { target: credentials.field; property: "text"; value: root.primaryView ? LockAttempt.passwordText : "" }
                    Binding { target: credentials.field; property: "cursorVisible"; value: lockScreenRoot.uiVisible && !credentials.checking && credentials.field.focus }
                    Connections {
                        target: credentials.field
                        function onTextEdited() {
                            LockAttempt.passwordText = credentials.field.text;
                            root.failure = "";
                            LockAttempt.activity();
                        }
                    }
                }

                actionItems: [Item { visible: false; implicitWidth: 0; implicitHeight: 0 }]

                Loader {
                    Layout.topMargin: Kirigami.Units.smallSpacing // some distance to the password field
                    Layout.fillWidth: true
                    Layout.preferredHeight: item ? item.implicitHeight : 0
                    active: config.showMediaControls
                    source: "MediaControls.qml"
                }
            }
        }

        Loader {
            z: 2
            active: root.primaryView && root.viewVisible
            // The password field and layout switcher already show the layout.
            // Filter the loader since Plasma's show() sets the item's visibility.
            visible: item?.icon !== "keyboard-layout"
            source: "LockOsd.qml"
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
                Layout.alignment: Qt.AlignBottom
                layouts: Array.from(keyboard.layoutsList, (layout, i) => ({ id: String(i), name: layout.longName }))
                activeIndex: keyboard.layout
                rtl: root.LayoutMirroring.enabled
                label: i18nd("plasma_login", "Keyboard layout")
                uiScale: Math.min(1, root.width / 420)
                popupAvailableWidth: root.width
                popupAvailableHeight: Math.max(0, footer.y + y - 12)
                popupHorizontalOffset: Math.max(-x, Math.min(rtl ? width - menu.width : 0, footer.width - x - menu.width))
                onLayoutRequested: id => keyboard.layout = Number(id)
                onRestoreTypingFocus: credentials.field.forceActiveFocus()
            }

            Item {
                Layout.fillWidth: true
            }

            Battery {
                Layout.alignment: Qt.AlignBottom
                Layout.bottomMargin: Math.max(0, (layoutIndicator.implicitHeight - implicitHeight) / 2)
            }

            ColumnLayout {
                Layout.alignment: Qt.AlignBottom
                Layout.fillWidth: false
                Layout.maximumWidth: footer.width * 0.45
                spacing: Kirigami.Units.smallSpacing
                visible: sessionManagement.canSuspend || sessionManagement.canHibernate || root.showSwitchUser

                SessionAction {
                    objectName: "lockSleepButton"
                    text: i18ndc("plasma_login", "Suspend to RAM", "Sleep")
                    icon.name: "system-suspend"
                    visible: sessionManagement.canSuspend
                    onClicked: {
                        root.clearPassword();
                        sessionManagement.suspend();
                    }
                }
                SessionAction {
                    objectName: "lockHibernateButton"
                    text: i18ndc("plasma_login", "Suspend to disk", "Hibernate")
                    icon.name: "system-hibernate"
                    visible: sessionManagement.canHibernate
                    onClicked: {
                        root.clearPassword();
                        sessionManagement.hibernate();
                    }
                }
                SessionAction {
                    objectName: "lockSwitchUserButton"
                    text: i18nd("plasma_login", "Switch User")
                    icon.name: "system-switch-user"
                    visible: root.showSwitchUser
                    onClicked: {
                        root.clearPassword();
                        LockAttempt.controlsVisible = false;
                        sessionManagement.switchUser();
                    }
                }
            }
        }
    }

    // Match the greeter: each output owns a clock, independently of which
    // surface handles authentication. Keep it above the wallpaper fader.
    Item {
        anchors.fill: parent
        opacity: lockScreenRoot.opacity

        DropShadow {
            id: clockShadow
            anchors.fill: clock
            source: clock
            visible: !root.softwareRendering && clock.visible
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
    }
}
