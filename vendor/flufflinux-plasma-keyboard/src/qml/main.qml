// Modified by FluffNet LLC, 2026-10-30.
/*
    SPDX-FileCopyrightText: 2024 Aleix Pol i Gonzalez <aleixpol@kde.org>
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

import QtQuick
import QtQuick.VirtualKeyboard
import QtQuick.VirtualKeyboard.Settings

import org.kde.plasma.keyboard
import org.kde.plasma.keyboard.lib as PlasmaKeyboard

import org.kde.kirigami as Kirigami

InputPanelWindow {
    id: root
    height: Screen.height
    width: Screen.width
    color: 'transparent'
    greeterDisplay: GreeterLayout.loginSession ? GreeterLayout.displayName : ""
    Loader {
        active: !GreeterLayout.loginSession
        sourceComponent: LockKeyboard {}
    }
    readonly property bool useXkb: GreeterLayout.loginSession || (GreeterLayout.locked && GreeterLayout.ready)
    Binding {
        target: PlasmaKeyboard.BreezeConstants
        property: "greeterViewportWidth"
        value: root.useXkb ? root.width : 0
    }
    Binding {
        target: PlasmaKeyboard.BreezeConstants
        property: "greeterViewportHeight"
        value: root.useXkb ? root.height : 0
    }

    onVisibleChanged: {
        if (!visible) {
            // Reset keyboard navigation when hidden
            // Note: keyboard property is internal Qt API
            if (inputPanel.keyboard.navigationModeActive) {
                inputPanel.keyboard.navigationModeActive = false;
            }

            // Close language dialog
            languageDialog.close();
        }
    }

    InputListenerItem {
        id: thing
        focus: true

        keyboardNavigationActive: inputPanel.keyboard.navigationModeActive

        onKeyNavigationPressed: (key) => {
            // HACK: invoke the Qt VirtualKeyboard keyboard navigation feature ourselves
            // See https://github.com/qt/qtvirtualkeyboard/blob/6d810ac41df96f1ad984f56e17f16860bec2abbf/src/virtualkeyboard/qvirtualkeyboardinputcontext_p.h#L110
            inputPanel.InputContext.priv.navigationKeyPressed(key, false);
        }
        onKeyNavigationReleased: (key) => {
            // HACK: invoke the Qt VirtualKeyboard keyboard navigation feature ourselves
            inputPanel.InputContext.priv.navigationKeyReleased(key, false);
        }
    }

    // Unified overlay system for diacritics, emoji, text expansion, etc.
    OverlayWindow {
        id: overlayWindow
        controller: thing.overlayController
        onCandidateSelected: (index) => thing.overlayController.commitCandidate(index)
    }

    interactiveRegion: panelWrapper.visible
        ? Qt.rect(panelWrapper.x, panelWrapper.y, panelWrapper.width, panelWrapper.height)
        : Qt.rect(0, 0, 0, 0)

    Kirigami.ShadowedRectangle {
        id: panelWrapper
        // Keep the surface initialized for Qt input-method focus, but do not
        // render or intercept input until the greeter requests the keyboard.
        visible: !GreeterLayout.loginSession || (GreeterLayout.panelRequested && Qt.inputMethod.visible)

        KeyboardTools {
            id: keyboardTools
            onHideRequested: inputPanel.keyboard.doKeyboardFunction(QtVirtualKeyboard.KeyboardFunction.HideInputPanel)
            anchors.centerIn: parent
            width: parent.width
            height: parent.height
        }

        LanguagePopup {
            id: languageDialog
            style: inputPanel.keyboard.style
            keyboardPanel: inputPanel

            onShowSettings: if (!GreeterLayout.enabled) root.showSettings()
        }

        // Whether the panel takes the full width of the screen
        readonly property bool isFullScreenWidth: PlasmaKeyboardSettings.panelFillScreenWidth

        color: PlasmaKeyboard.BreezeConstants.keyboardBackgroundColor

        // Provide shadow and radius when the keyboard is detached from edges
        corners {
            // The window isn't floating, so only curve the top
            bottomLeftRadius: Kirigami.Units.cornerRadius
            bottomRightRadius: Kirigami.Units.cornerRadius
            topLeftRadius: isFullScreenWidth ? 0 : Kirigami.Units.cornerRadius
            topRightRadius: isFullScreenWidth ? 0 : Kirigami.Units.cornerRadius
        }
        shadow {
            size: isFullScreenWidth ? 0 : 16
            color: Qt.rgba(0, 0, 0, 0.3)
        }

        // Starting x and y centers the panel on the bottom
        x: (root.width / 2) - (width / 2)
        y: root.height - height

        // Padding for background corners and panel drag area
        readonly property real padding: isFullScreenWidth ? 0 : Kirigami.Units.largeSpacing

        // Never let width & height to be 0, otherwise it can cause problems for setting interactiveRegion
        width: inputPanel.width > 0 ? (inputPanel.width + padding * 2) : 100
        height: inputPanel.height > 0 ? (inputPanel.height + padding * 2) : 100

        InputPanel {
            id: inputPanel
            anchors {
                top: parent.top
                topMargin: parent.padding
                left: parent.left
                leftMargin: parent.padding
            }

            // height is calculated by InputPanel
            width: inputPanel.keyboard.style
                ? Math.min(inputPanel.keyboard.style.aspectRatio * inputPanel.keyboard.style.targetKeyboardHeight,
                           Math.max(1, root.width - parent.padding * 2)) : 0

            enabled: !root.useXkb || GreeterLayout.ready
            focusPolicy: Qt.NoFocus
            externalLanguageSwitchEnabled: true
            onExternalLanguageSwitch: (localeList, currentIndex) => {
                languageDialog.show(inputPanel.keyboard.activeKey, localeList, currentIndex)
            }

            function updateLocales() {
                if (root.useXkb) {
                    VirtualKeyboardSettings.activeLocales = ["en_US"];
                    VirtualKeyboardSettings.locale = "en_US";
                    // The greeter owns layout switching. Keep ABC/symbol keys.
                    VirtualKeyboardSettings.visibleFunctionKeys &= ~QtVirtualKeyboard.KeyboardFunctionKeys.Language;
                    return;
                }
                if (PlasmaKeyboardSettings.enabledLocales.length === 0) {
                    // If there are no enabled locales, set it to the current locale
                    // NOTE: If Qt.locale().name is not valid, then all keyboard layouts will be shown.
                    let locale = Qt.locale().name;
                    if (locale === "C") {
                        locale = "en_US";
                    }
                    VirtualKeyboardSettings.activeLocales = [locale];
                } else {
                    VirtualKeyboardSettings.activeLocales = PlasmaKeyboardSettings.enabledLocales;
                }
            }

            // Save the live desktop selection, including a user-selected
            // language that differs from the first configured locale.
            property var desktopSettings: null
            Connections {
                target: root
                function onUseXkbChanged() {
                    if (GreeterLayout.loginSession) return;
                    languageDialog.close();
                    keyboardTools.close();
                    InputContext.inputEngine.virtualKeyCancel();
                    if (root.useXkb) {
                        inputPanel.desktopSettings = {
                            path: VirtualKeyboardSettings.layoutPath,
                            locale: VirtualKeyboardSettings.locale,
                            keys: VirtualKeyboardSettings.visibleFunctionKeys
                        };
                        VirtualKeyboardSettings.layoutPath = "file:///usr/share/plasma/keyboard/greeter-layouts";
                        inputPanel.updateLocales();
                    } else if (inputPanel.desktopSettings) {
                        const saved = inputPanel.desktopSettings;
                        VirtualKeyboardSettings.layoutPath = saved.path;
                        VirtualKeyboardSettings.visibleFunctionKeys = saved.keys;
                        inputPanel.updateLocales();
                        VirtualKeyboardSettings.locale = saved.locale;
                        inputPanel.desktopSettings = null;
                    }
                }
            }

            Connections {
                target: VirtualKeyboardSettings
                function onAvailableLocalesChanged() {
                    inputPanel.updateLocales();
                }
            }

            Connections {
                target: PlasmaKeyboardSettings
                function onEnabledLocalesChanged() {
                    inputPanel.updateLocales();
                }
            }

            Component.onCompleted: {
                VirtualKeyboardSettings.styleName = "Breeze";
                inputPanel.updateLocales();
            }
        }
    }
}
