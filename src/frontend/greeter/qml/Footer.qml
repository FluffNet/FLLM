// Modified by FluffNet LLC, 2026-10-30.
/*
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC2

import org.kde.breeze.components as BreezeComponents
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PlasmaComponents
import org.kde.plasma.login as PlasmaLogin

/*!
  A footer for the login and lock screens that contains components for e.g. 
  switching keyboard layouts and showing the on-screen keyboard.
*/
RowLayout {
    // Note: The containment masks on the buttons stretch their clickable area to
    // the screen edges, essentially making them adhere to Fitts's law.
    //
    // Due to virtual keyboard button having an icon, buttons may have
    // different heights, so fillHeight is required.

    id: root

    component PowerMenuItem: PlasmaComponents.MenuItem {
        id: powerItem
        implicitHeight: Math.max(background ? background.implicitHeight : 0,
                                 Math.max(contentItem.implicitHeight, indicator ? indicator.implicitHeight : 0)
                                 + topPadding + bottomPadding) + 6
        readonly property real fittedWidth: Math.ceil(contentItem.implicitWidth) + leftPadding + rightPadding

        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
    }

    /*!
      Signal emitted when the on-screen keyboard button is clicked.

      This signal is used to notify the login and lock screens that the on-screen
      keyboard is being activated, so they can ensure focus is set on the input field.
    */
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
        value: keyboardButton.menu.opened || powerMenu.opened
    }

    Connections {
        target: PlasmaLogin.GreeterState
        function onDismissMenus(): void {
            keyboardButton.menu.close();
            powerMenu.close();
        }
    }

    KeyboardIndicator {
        id: keyboardButton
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
        popupAvailableHeight: Math.max(0, root.y - 12)
        popupHorizontalOffset: Math.max(-x, Math.min(rtl ? width - menu.width : 0, root.width - x - menu.width))
        label: i18nd("plasma_login", "Keyboard layout")
        onLayoutRequested: id => PlasmaLogin.Keyboard.switchLayout(Number(id))
        onRestoreTypingFocus: root.oskActivated()
    }

    Item {
        Layout.fillWidth: true
    }

    BreezeComponents.Battery {}

    PlasmaComponents.Button {
        id: powerButton
        flat: true
        icon.name: "system-shutdown"
        icon.width: Kirigami.Units.iconSizes.medium
        icon.height: Kirigami.Units.iconSizes.medium
        Accessible.name: i18nd("plasma_login", "Power options")
        Layout.preferredWidth: keyboardButton.implicitHeight
        Layout.minimumWidth: keyboardButton.implicitHeight
        Layout.maximumWidth: keyboardButton.implicitHeight
        Layout.preferredHeight: keyboardButton.implicitHeight
        Layout.alignment: Qt.AlignVCenter
        onClicked: powerMenu.opened ? powerMenu.close() : powerMenu.open()
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        QQC2.ToolTip.visible: hovered && !powerMenu.opened
        QQC2.ToolTip.text: Accessible.name
        QQC2.ToolTip.delay: 500

        PlasmaComponents.Menu {
            id: powerMenu
            parent: powerButton
            y: -height - Kirigami.Units.smallSpacing
            x: Math.max(-powerButton.x, Math.min(0, root.width - powerButton.x - width))
            width: {
                let longest = 0;
                for (let i = 0; i < count; ++i) {
                    const item = itemAt(i);
                    if (item && item.visible && item.fittedWidth !== undefined)
                        longest = Math.max(longest, item.fittedWidth);
                }
                return Math.min(root.width, longest + leftPadding + rightPadding);
            }
            closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutsideParent
            onClosed: root.oskActivated()

            PowerMenuItem {
                text: i18ndc("plasma_login", "Suspend to RAM", "Sleep")
                icon.name: "system-suspend"
                visible: PlasmaLogin.SessionManagement.canSuspend
                height: visible ? implicitHeight : 0
                onTriggered: {
                    PlasmaLogin.GreeterState.clearPasswords();
                    PlasmaLogin.SessionManagement.suspend();
                }
            }
            PowerMenuItem {
                text: i18ndc("plasma_login", "Suspend to disk", "Hibernate")
                icon.name: "system-hibernate"
                visible: PlasmaLogin.SessionManagement.canHibernate
                height: visible ? implicitHeight : 0
                onTriggered: {
                    PlasmaLogin.GreeterState.clearPasswords();
                    PlasmaLogin.SessionManagement.hibernate();
                }
            }
            PowerMenuItem {
                text: i18nd("plasma_login", "Restart")
                icon.name: "system-reboot"
                visible: PlasmaLogin.SessionManagement.canReboot
                height: visible ? implicitHeight : 0
                onTriggered: PlasmaLogin.SessionManagement.requestReboot(PlasmaLogin.SessionManagement.ConfirmationMode.Skip)
            }
            PowerMenuItem {
                text: i18nd("plasma_login", "Shut Down")
                icon.name: "system-shutdown"
                visible: PlasmaLogin.SessionManagement.canShutdown
                height: visible ? implicitHeight : 0
                onTriggered: PlasmaLogin.SessionManagement.requestShutdown(PlasmaLogin.SessionManagement.ConfirmationMode.Skip)
            }
            PlasmaComponents.MenuSeparator {}
            PowerMenuItem {
                readonly property bool showList: PlasmaLogin.GreeterState.loginState === PlasmaLogin.GreeterState.LoginState.UserPrompt
                text: showList ? i18nd("plasma_login", "List Users") : i18ndc("plasma_login", "For switching to a username and password prompt", "Other User…")
                icon.name: showList ? "system-user-list" : "system-user-prompt"
                onTriggered: PlasmaLogin.GreeterState.loginState = showList ? PlasmaLogin.GreeterState.LoginState.UserList : PlasmaLogin.GreeterState.LoginState.UserPrompt
            }
        }
    }
}
