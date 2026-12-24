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
import org.kde.plasma.components as PlasmaComponents3
import org.kde.plasma.extras as PlasmaExtras
import org.kde.kirigami as Kirigami
import org.kde.plasma.workspace.keyboardlayout as Keyboards

ColumnLayout {
    id: root
    Layout.fillWidth: true

    readonly property alias field: passwordBox
    readonly property alias button: loginButton
    property alias authenticationError: authenticationErrorLabel.text
    property bool centerAuthenticationError: false
    property bool alignWithUsername: false
    property bool navigateUsers: false
    property bool passwordRequired: true
    property bool ready: true
    property bool checking: false
    required property bool canSubmit
    required property string submitLabel
    required property bool fingerprintAvailable
    required property var layouts
    required property int activeLayout
    // Both the greeter and KWin supply XKB identifiers. Only the field
    // abbreviates them, so the picker can still distinguish US and UK.
    readonly property string layoutCode: {
        if (layouts.length <= 1 || activeLayout < 0 || activeLayout >= layouts.length) return "";
        const code = (layouts[activeLayout]?.shortName ?? "").toUpperCase();
        if (code === "US" || code === "GB") return "EN";
        if (code === "IL") return "HE";
        if (code === "ARA") return "AR";
        return code;
    }
    property real fontSize: Kirigami.Theme.defaultFont.pointSize
    property bool keyboardVisible: Keyboards.KWinVirtualKeyboard.visible

    signal keyboardRequested(bool visible)
    signal submit()
    signal previousUser()
    signal nextUser()
    signal escapeRequested()

    function showRetry() {
        // A failed scan may itself reveal the controls. The indicator only
        // becomes visible on the next frame of the fade-in.
        if (root.fingerprintAvailable) fingerprintFeedback.restart();
    }

    GridLayout {
        columns: 3
        Layout.fillWidth: true
        // In the username form, place the side buttons outside the field width.
        Layout.leftMargin: root.alignWithUsername ? (onScreenKeyboardButton.visible ? -(onScreenKeyboardButton.width + columnSpacing) : 0) : -3
        Layout.rightMargin: root.alignWithUsername ? (loginButton.visible ? -(loginButton.width + columnSpacing) : 0) : -3

        Item {
            visible: passwordBox.visible && authenticationErrorLabel.text.length > 0
            implicitHeight: authenticationErrorLabel.implicitHeight
            Layout.row: 0
            Layout.column: 1
            Layout.columnSpan: 2
            Layout.fillWidth: true

            PlasmaComponents3.Label {
                id: authenticationErrorLabel
                objectName: "authenticationErrorLabel"
                anchors.left: parent.left
                anchors.leftMargin: root.centerAuthenticationError ? Math.max(0, (passwordBox.width - width) / 2) : 0
                width: Math.min(implicitWidth, parent.width)
                readonly property bool lightBackground:
                    0.2126 * passwordBox.palette.base.r
                    + 0.7152 * passwordBox.palette.base.g
                    + 0.0722 * passwordBox.palette.base.b >= 0.5
                color: lightBackground ? "#912027" : "#ff9c96"
                background: Rectangle {
                    color: authenticationErrorLabel.lightBackground ? "#ffffff" : "#292127"
                    radius: Kirigami.Units.smallSpacing
                }
                padding: Kirigami.Units.smallSpacing
                readonly property var messageLocale: Qt.uiLanguage.length ? Qt.locale(Qt.uiLanguage) : Qt.locale()
                font.pointSize: root.fontSize + (root.centerAuthenticationError && messageLocale.name.split("_")[0] === "he" ? 1 : 0)
                horizontalAlignment: root.centerAuthenticationError ? Text.AlignHCenter : Text.AlignLeft
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
            }
        }

        PlasmaComponents3.ToolButton {
            id: onScreenKeyboardButton
            Layout.row: 1
            Layout.column: 0
            focusPolicy: Qt.NoFocus
            visible: passwordBox.visible
            enabled: root.ready
            readonly property string actionLabel: root.keyboardVisible
                ? i18nd("plasma_login", "Hide On-Screen Keyboard")
                : i18nd("plasma_login", "Show On-Screen Keyboard")
            display: QQC2.AbstractButton.IconOnly
            Accessible.name: actionLabel
            QQC2.ToolTip.visible: hovered
            QQC2.ToolTip.text: actionLabel
            QQC2.ToolTip.delay: 500
            icon.name: root.keyboardVisible ? "input-keyboard-virtual-hide" : "input-keyboard-virtual-show"
            Layout.preferredHeight: passwordBox.implicitHeight
            Layout.preferredWidth: passwordBox.implicitHeight
            onClicked: {
                passwordBox.forceActiveFocus();
                if (root.keyboardVisible) {
                    root.keyboardRequested(false);
                    Keyboards.KWinVirtualKeyboard.active = false;
                } else {
                    root.keyboardRequested(true);
                    Keyboards.KWinVirtualKeyboard.forceActivate();
                }
            }
            Keys.onEnterPressed: clicked()
            Keys.onReturnPressed: clicked()
        }

        PlasmaExtras.PasswordField {
            id: passwordBox
            objectName: "loginPasswordField"
            Layout.row: 1
            Layout.column: 1
            Binding {
                target: passwordBox.rightActions[0]
                property: "text"
                value: passwordBox.showPassword ? i18nd("plasma_login", "Hide Password") : i18nd("plasma_login", "Show Password")
            }

            Kirigami.Icon {
                id: fingerprintIndicator
                objectName: "fingerprintIndicator"
                parent: passwordBox._rightActionsRow
                visible: passwordBox.visible && root.fingerprintAvailable
                source: "fingerprint-symbolic"
                color: passwordBox.palette.text
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Layout.preferredWidth
                Layout.alignment: Qt.AlignVCenter
                onVisibleChanged: if (!visible) fingerprintFeedback.stop()

                readonly property string description: i18nd("plasma_login", "Place your finger on the fingerprint reader")
                Accessible.role: Accessible.Graphic
                Accessible.name: description
                QQC2.ToolTip.visible: fingerprintHover.hovered
                QQC2.ToolTip.text: description
                QQC2.ToolTip.delay: 500

                HoverHandler { id: fingerprintHover }
            }

            PlasmaComponents3.Label {
                color: GreeterForeground.color
                objectName: "password-layout-code"
                parent: passwordBox._rightActionsRow
                text: root.layoutCode
                Layout.preferredWidth: implicitWidth + Kirigami.Units.smallSpacing
                visible: passwordBox.visible && root.layoutCode.length > 0
                Layout.fillHeight: true
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                font.pointSize: Math.max(8, root.fontSize - 2)
                font.weight: Font.Medium
                Accessible.name: i18nd("plasma_login", "Active keyboard layout: %1", text)
            }

            enabled: root.ready
            font.pointSize: root.fontSize + 1
            Layout.fillWidth: true
            placeholderText: i18nd("plasma_login", "Password")
            focus: !root.alignWithUsername

            readOnly: root.checking
            onAccepted: if (!root.checking) root.submit()
            visible: root.passwordRequired

            Keys.onEscapePressed: event => {
                event.accepted = root.navigateUsers;
                if (event.accepted) root.escapeRequested();
            }
            Keys.onPressed: event => {
                if (!root.navigateUsers || text.length) return;
                if (event.key === Qt.Key_Left) {
                    root.previousUser();
                    event.accepted = true;
                } else if (event.key === Qt.Key_Right) {
                    root.nextUser();
                    event.accepted = true;
                }
            }
        }

        PlasmaComponents3.Button {
            id: loginButton
            objectName: "loginSubmitButton"
            Layout.row: 1
            Layout.column: 2
            enabled: !root.checking && root.canSubmit
            Accessible.name: root.submitLabel
            Layout.preferredHeight: passwordBox.implicitHeight
            Layout.preferredWidth: text.length === 0 ? loginButton.Layout.preferredHeight : -1

            icon.name: text.length === 0 && !root.checking ? (root.LayoutMirroring.enabled ? "go-previous" : "go-next") : ""

            PlasmaComponents3.BusyIndicator {
                anchors.centerIn: parent
                width: Kirigami.Units.iconSizes.small
                height: width
                running: root.checking && root.passwordRequired
                visible: running
            }

            text: root.passwordRequired ? "" : root.submitLabel
            onClicked: root.submit()
            Keys.onEnterPressed: clicked()
            Keys.onReturnPressed: clicked()
        }
    }

    PlasmaComponents3.Label {
        objectName: "fingerprintRetryMessage"
        Layout.fillWidth: true
        visible: fingerprintIndicator.visible && fingerprintFeedback.running
        text: i18nd("plasma_login", "Fingerprint does not match")
        textFormat: Text.PlainText
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap

        Timer {
            id: fingerprintFeedback
            interval: Kirigami.Units.humanMoment
        }
    }
}
