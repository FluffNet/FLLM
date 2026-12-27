// Modified by FluffNet LLC, 2026-10-30.
/*
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

import QtQuick
import QtQuick.Layouts

import org.kde.breeze.components as BreezeComponents
import org.kde.kirigami as Kirigami
import org.kde.plasma.login as PlasmaLogin

RowLayout {
    id: root
    required property font accountNameFont
    readonly property bool confirming: actions.confirming
    function dismissConfirmation() { actions.dismiss(); }

    signal selectUsername()
    signal oskActivated

    anchors {
        bottom: parent.bottom
        left: parent.left
        right: parent.right
        margins: Kirigami.Units.largeSpacing
    }

    spacing: Kirigami.Units.smallSpacing

    Binding {
        target: PlasmaLogin.GreeterState
        property: "greeterHasFooterPopup"
        when: root.visible
        value: keyboardButton.menu.opened || actions.confirming
    }

    Connections {
        target: PlasmaLogin.GreeterState
        function onDismissMenus(): void {
            keyboardButton.menu.close();
            actions.dismiss();
        }
    }

    KeyboardIndicator {
        id: keyboardButton
        Layout.alignment: Qt.AlignBottom
        layouts: PlasmaLogin.Keyboard.layouts
        activeIndex: PlasmaLogin.Keyboard.activeIndex
        enabled: PlasmaLogin.Keyboard.ready
        rtl: Qt.application.layoutDirection === Qt.RightToLeft
        uiScale: Math.min(1, root.width / 420)
        Layout.minimumWidth: implicitWidth
        Layout.maximumWidth: implicitWidth
        Layout.preferredWidth: implicitWidth
        Layout.preferredHeight: implicitHeight
        popupAvailableWidth: root.width
        popupAvailableHeight: Math.max(0, root.y + y - 12)
        popupHorizontalOffset: Math.max(-x, Math.min(rtl ? width - menu.width : 0, root.width - x - menu.width))
        label: i18nd("plasma_login", "Keyboard layout")
        onLayoutRequested: id => PlasmaLogin.Keyboard.switchLayout(Number(id))
        onRestoreTypingFocus: root.oskActivated()
    }

    Item {
        Layout.fillWidth: true
    }

    BreezeComponents.Battery {
        Layout.alignment: Qt.AlignBottom
        Layout.bottomMargin: Math.max(0, (keyboardButton.implicitHeight - implicitHeight) / 2)
    }

    SessionActions {
        id: actions
        session: PlasmaLogin.SessionManagement
        accountNameFont: root.accountNameFont
        signedIn: Object.keys(PlasmaLogin.Authenticator.connectionStatuses).length > 0
        checkSessions: () => PlasmaLogin.SessionInfo.desktopStatus()
        canChangeUser: PlasmaLogin.UserModel.count > 1 || PlasmaLogin.SessionInfo.directoryLogins
        listUsers: PlasmaLogin.GreeterState.loginState === PlasmaLogin.GreeterState.LoginState.UserPrompt
        onChangeUser: {
            if (PlasmaLogin.GreeterState.beyondUserLimit) {
                // The username form is already the only view for large directories.
                root.selectUsername();
                return;
            }
            PlasmaLogin.GreeterState.loginState = listUsers
                ? PlasmaLogin.GreeterState.LoginState.UserList : PlasmaLogin.GreeterState.LoginState.UserPrompt;
        }
        onClearInput: {
            PlasmaLogin.GreeterState.clearPasswords();
            PlasmaLogin.Keyboard.requestVirtualKeyboard(false);
        }
        onDismissed: if (root.visible) root.oskActivated()
    }
}
