// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PlasmaComponents3
import org.kde.plasma.private.sessions as Sessions

ColumnLayout {
    id: root
    objectName: "sessionActions"
    required property var session
    required property font accountNameFont
    required property bool canChangeUser
    property bool lockScreen: false
    property bool listUsers: false
    property bool signedIn: false
    required property var checkSessions
    readonly property bool confirming: confirmation.visible

    signal clearInput()
    signal changeUser()
    signal dismissed()

    Layout.alignment: Qt.AlignBottom
    Layout.fillWidth: false
    Layout.maximumWidth: parent.width * 0.45
    spacing: Kirigami.Units.smallSpacing
    visible: session.canSuspend || (lockScreen && session.canHibernate)
        || session.canReboot || session.canShutdown || canChangeUser
    onVisibleChanged: if (!visible) dismiss()
    onEnabledChanged: if (!enabled) dismiss()
    onSignedInChanged: if (confirming) confirmation.refreshWarning()

    Timer {
        interval: 3000
        running: confirmation.opened
        repeat: true
        onTriggered: confirmation.refreshWarning()
    }

    function dismiss() {
        confirmation.close();
    }

    component SessionAction: PlasmaComponents3.Button {
        id: actionButton
        enabled: !root.confirming
        flat: true
        Accessible.name: text
        Layout.fillWidth: true
        Layout.minimumHeight: Kirigami.Units.gridUnit * 2.5
        leftPadding: Kirigami.Units.largeSpacing
        rightPadding: Kirigami.Units.largeSpacing
        topPadding: Kirigami.Units.smallSpacing
        bottomPadding: Kirigami.Units.smallSpacing
        background: Rectangle {
            // Keep keyboard focus distinct from hover, independent of the desktop accent.
            readonly property color contrast: GreeterForeground.color.hslLightness >= 0.5 ? "black" : "white"
            radius: Kirigami.Units.cornerRadius
            border.width: actionButton.visualFocus ? 2 : 0
            border.color: contrast
            color: Qt.alpha(contrast, actionButton.down ? 0.30 : actionButton.hovered ? 0.15 : 0)
        }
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
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) clicked(); }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) clicked(); }
    }

    SessionAction {
        objectName: "lockSleepButton"
        text: i18ndc("plasma_login", "Suspend to RAM", "Sleep")
        icon.name: "system-suspend"
        visible: !root.confirming && root.session.canSuspend
        onClicked: {
            root.clearInput();
            root.session.suspend();
        }
    }
    SessionAction {
        objectName: "lockHibernateButton"
        text: i18ndc("plasma_login", "Suspend to disk", "Hibernate")
        icon.name: "system-hibernate"
        visible: !root.confirming && root.lockScreen && root.session.canHibernate
        onClicked: {
            root.clearInput();
            root.session.hibernate();
        }
    }
    SessionAction {
        objectName: "lockRestartButton"
        text: i18nd("plasma_login", "Restart")
        icon.name: "system-reboot"
        visible: !root.confirming && root.session.canReboot
        onClicked: confirmation.ask(true)
    }
    SessionAction {
        objectName: "lockShutdownButton"
        text: i18nd("plasma_login", "Shut Down")
        icon.name: "system-shutdown"
        visible: !root.confirming && root.session.canShutdown
        onClicked: confirmation.ask(false)
    }
    SessionAction {
        objectName: "lockSwitchUserButton"
        text: root.listUsers ? i18nd("plasma_login", "List Users") : i18nd("plasma_login", "Switch User")
        icon.name: root.listUsers ? "system-user-list" : "system-switch-user"
        visible: !root.confirming && root.canChangeUser
        onClicked: {
            root.clearInput();
            root.changeUser();
        }
    }

    Controls.Popup {
        id: confirmation
        objectName: "powerConfirmation"
        property bool restart: false
        property int desktopStatus: 0
        readonly property bool warning: desktopStatus > 0
        readonly property bool allowed: restart ? root.session.canReboot : root.session.canShutdown
        onAllowedChanged: if (!allowed) close()

        function currentStatus() {
            return Math.max(root.lockScreen || root.signedIn ? 1 : 0, root.checkSessions());
        }
        function ask(reboot: bool) {
            if (visible || !root.visible || !root.enabled) return;
            restart = reboot;
            if (!allowed) return;
            desktopStatus = currentStatus();
            root.clearInput();
            open();
        }
        function focusCancel() {
            cancelButton.forceActiveFocus(Qt.TabFocusReason);
            // Reopening can restore focus to Cancel with PopupFocusReason.
            cancelButton.focusReason = Qt.TabFocusReason;
        }
        function refreshWarning() {
            const status = currentStatus();
            if (status === desktopStatus) return false;
            desktopStatus = status;
            focusCancel();
            return true;
        }
        function acceptAction() {
            if (!opened || !activeFocus || !allowed || !root.visible || !root.enabled) return;
            // Never accept a warning the user hasn't seen.
            if (refreshWarning()) return;
            close();
            if (restart)
                root.session.requestReboot(Sessions.SessionManagement.ConfirmationMode.Skip);
            else
                root.session.requestShutdown(Sessions.SessionManagement.ConfirmationMode.Skip);
        }

        parent: Controls.Overlay.overlay
        popupType: Controls.Popup.Item
        modal: true
        dim: false
        focus: true
        // The locker handles Escape on key release, before powering off displays.
        closePolicy: Controls.Popup.CloseOnPressOutside
            | (root.lockScreen ? Controls.Popup.NoAutoClose : Controls.Popup.CloseOnEscape)
        onOpened: focusCancel()
        onClosed: root.dismissed()
        padding: Kirigami.Units.largeSpacing * 2
        margins: Kirigami.Units.largeSpacing
        width: Math.min(root.Window.width - margins * 2, Kirigami.Units.gridUnit * 19)
        // The action column collapses while this popup owns the corner.
        x: root.LayoutMirroring.enabled ? margins : root.Window.width - width - margins
        y: root.Window.height - height - margins
        background: Rectangle {
            color: Qt.alpha(confirmation.palette.window, 0.96)
            border.color: Qt.alpha(confirmation.palette.windowText, 0.32)
            radius: Kirigami.Units.cornerRadius
        }
        contentItem: ColumnLayout {
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            spacing: Kirigami.Units.largeSpacing
            Text {
                objectName: "powerQuestion"
                Layout.fillWidth: true
                text: confirmation.restart ? i18nd("plasma_login", "Restart this computer?")
                                           : i18nd("plasma_login", "Shut down this computer?")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: confirmation.palette.windowText
                font.bold: true
                font.pointSize: Kirigami.Theme.defaultFont.pointSize + 1
                horizontalAlignment: Text.AlignLeft
            }
            Text {
                objectName: "powerWarning"
                Layout.fillWidth: true
                visible: confirmation.warning
                text: confirmation.desktopStatus === 2
                    ? i18nd("plasma_login", "Anyone signed in, including remote users, could lose unsaved work.")
                    : i18nd("plasma_login", "Anyone signed in could lose unsaved work.")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: confirmation.palette.windowText
                horizontalAlignment: Text.AlignLeft
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.largeSpacing
                Item { Layout.fillWidth: true }
                PlasmaComponents3.Button {
                    id: cancelButton
                    objectName: "cancelPower"
                    text: i18nd("plasma_login", "Cancel")
                    KeyNavigation.tab: confirmButton
                    KeyNavigation.backtab: confirmButton
                    onClicked: confirmation.close()
                    Keys.onReturnPressed: confirmation.close()
                    Keys.onEnterPressed: confirmation.close()
                }
                PlasmaComponents3.Button {
                    id: confirmButton
                    objectName: "confirmPower"
                    text: confirmation.restart ? i18nd("plasma_login", "Restart") : i18nd("plasma_login", "Shut Down")
                    icon.name: confirmation.restart ? "system-reboot" : "system-shutdown"
                    onClicked: confirmation.acceptAction()
                    // Require a complete key stroke on this button. Fingerprint
                    // success or a changed warning can revoke focus mid-press.
                    property int pressedKey: 0
                    onActiveFocusChanged: if (!activeFocus) pressedKey = 0
                    Keys.onPressed: event => {
                        if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter) return;
                        event.accepted = true;
                        if (!event.isAutoRepeat) pressedKey = event.key;
                    }
                    Keys.onReleased: event => {
                        if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter) return;
                        event.accepted = true;
                        if (event.isAutoRepeat || event.key !== pressedKey) return;
                        pressedKey = 0;
                        if (activeFocus) confirmation.acceptAction();
                    }
                }
            }
        }
    }
}
