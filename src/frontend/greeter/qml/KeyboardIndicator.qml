// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
// Adapted from FluffNet/fluffsetup qml/KeyboardIndicator.qml.
// FluffNet authorized this contribution under GPL-2.0-or-later on 2026-10-29.

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.plasma.components as PlasmaComponents
import org.kde.kirigami as Kirigami

PlasmaComponents.ToolButton {
    id: layoutIndicator
    property var layouts: []
    property int activeIndex: -1
    property bool rtl: false
    property real uiScale: 1
    property real popupAvailableWidth: 960
    property real popupAvailableHeight: 600
    property real popupHorizontalOffset: rtl ? width - layoutMenu.width : 0
    property string label: "Keyboard layout"
    readonly property var activeLayout: activeIndex >= 0 && activeIndex < layouts.length ? layouts[activeIndex] : null
    readonly property bool hasMultipleLayouts: layouts.length > 1
    property alias menu: layoutMenu
    signal layoutRequested(string id)
    signal restoreTypingFocus()
    objectName: "keyboard-indicator"
    visible: hasMultipleLayouts
    implicitWidth: Math.min(popupAvailableWidth, Math.ceil(labelWidth + 22 * uiScale + menuArrow.implicitWidth + 12 * uiScale + leftPadding + rightPadding))
    implicitHeight: Math.max(Math.round(64 * uiScale), layoutName.implicitHeight + topPadding + bottomPadding)
    readonly property string buttonLabel: (activeLayout ? activeLayout.name : label).replace(/\s+(\([^()]+\))$/, "\n$1")
    leftPadding: Math.round(8 * uiScale)
    rightPadding: leftPadding
    topPadding: Math.round(8 * uiScale)
    bottomPadding: topPadding
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    Accessible.name: label + (activeLayout ? ": " + activeLayout.name : "")
    LayoutMirroring.enabled: rtl
    LayoutMirroring.childrenInherit: true
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
    Keys.onDownPressed: { if (!layoutMenu.opened) clicked() }
    Keys.onUpPressed: { if (!layoutMenu.opened) clicked() }
    onClicked: {
        if (!hasMultipleLayouts) return
        if (layoutMenu.opened) layoutMenu.close()
        else {
            layoutMenu.open()
            layoutMenu.currentIndex = Math.max(0, activeIndex)
        }
    }
    onVisibleChanged: if (!visible) layoutMenu.close()
    onEnabledChanged: if (!enabled) layoutMenu.close()
    onRtlChanged: layoutMenu.close()
    onLayoutsChanged: layoutMenu.close()

    FontMetrics { id: labelMetrics; font: layoutName.font }
    readonly property real labelWidth: Math.ceil(Math.max(...buttonLabel.split("\n").map(line => labelMetrics.advanceWidth(line)))) + 4 * uiScale
    contentItem: RowLayout {
        spacing: Math.round(6 * layoutIndicator.uiScale)
        Kirigami.Icon {
            objectName: "keyboard-indicator-icon"
            Layout.preferredWidth: Math.round(22 * layoutIndicator.uiScale)
            Layout.preferredHeight: Math.round(22 * layoutIndicator.uiScale)
            source: "globe-symbolic"
            isMask: true
            color: Kirigami.Theme.textColor
            opacity: layoutIndicator.enabled ? 1 : 0.5
        }
        Text {
            id: layoutName
            objectName: "keyboard-indicator-name"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: layoutIndicator.labelWidth
            Layout.alignment: Qt.AlignVCenter
            text: String.fromCharCode(0x2068) + layoutIndicator.buttonLabel + String.fromCharCode(0x2069)
            color: Kirigami.Theme.textColor
            font.pixelSize: Math.round(14 * layoutIndicator.uiScale)
            font.weight: Font.Medium
            wrapMode: Text.NoWrap
            maximumLineCount: 2
            horizontalAlignment: layoutIndicator.rtl ? Text.AlignRight : Text.AlignLeft
            LayoutMirroring.enabled: false
            verticalAlignment: Text.AlignVCenter
        }
        Text {
            id: menuArrow
            text: "▾"
            color: Kirigami.Theme.textColor
            font.pixelSize: Math.round(14 * layoutIndicator.uiScale)
        }
    }
    ToolTip.visible: hovered && !layoutMenu.opened
    ToolTip.text: Accessible.name
    ToolTip.delay: 500

    Popup {
        id: layoutMenu
        objectName: "keyboard-indicator-menu"
        property alias currentIndex: menuView.currentIndex
        readonly property int count: menuView.count
        function itemAt(index) { return menuView.itemAtIndex(index) }
        function chooseCurrent() {
            if (currentIndex >= 0 && currentIndex < layoutIndicator.layouts.length) {
                layoutIndicator.layoutRequested(layoutIndicator.layouts[currentIndex].id)
                close()
            }
        }
        popupType: Popup.Item
        parent: layoutIndicator
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        padding: Math.round(6 * layoutIndicator.uiScale)
        width: Math.min(Math.round(360 * layoutIndicator.uiScale), layoutIndicator.popupAvailableWidth)
        x: layoutIndicator.popupHorizontalOffset
        y: -height - Math.round(6 * layoutIndicator.uiScale)
        margins: 0
        height: Math.min(implicitHeight, layoutIndicator.popupAvailableHeight)
        background: Rectangle {
            color: "#202427"
            border.color: "#454a50"
            radius: Math.round(8 * layoutIndicator.uiScale)
        }
        contentItem: ListView {
            id: menuView
            implicitHeight: contentHeight
            model: layoutIndicator.layouts
            interactive: contentHeight > height
            keyNavigationEnabled: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            LayoutMirroring.enabled: layoutIndicator.rtl
            LayoutMirroring.childrenInherit: true
            Keys.onSpacePressed: layoutMenu.chooseCurrent()
            Keys.onEscapePressed: layoutMenu.close()
            Keys.onReturnPressed: layoutMenu.chooseCurrent()
            Keys.onEnterPressed: layoutMenu.chooseCurrent()
            Kirigami.WheelHandler {
                target: menuView
                blockTargetWheel: true
                scrollFlickableTarget: true
                filterMouseEvents: false
            }
            ScrollBar.vertical: ScrollBar {}
            delegate: ItemDelegate {
                id: choice
                required property int index
                required property var modelData
                objectName: "keyboard-indicator-choice-" + modelData.id
                width: menuView.width
                text: modelData.name
                checked: index === layoutIndicator.activeIndex
                highlighted: index === menuView.currentIndex
                focusPolicy: Qt.NoFocus
                implicitHeight: Math.max(Math.round(44 * layoutIndicator.uiScale), contentItem.implicitHeight + topPadding + bottomPadding)
                Accessible.role: Accessible.ListItem
                Accessible.checkable: true
                Accessible.checked: checked
                background: Rectangle {
                    radius: Math.round(4 * layoutIndicator.uiScale)
                    color: choice.down ? "#454a50" : choice.highlighted || choice.hovered ? "#353a40" : "transparent"
                }
                contentItem: RowLayout {
                    spacing: Math.round(8 * layoutIndicator.uiScale)
                    Text {
                        Layout.preferredWidth: Math.round(18 * layoutIndicator.uiScale)
                        text: choice.checked ? "✓" : ""
                        color: "#eff0f1"
                        font.pixelSize: Math.round(15 * layoutIndicator.uiScale)
                    }
                    Text {
                        Layout.fillWidth: true
                        LayoutMirroring.enabled: false
                        text: String.fromCharCode(0x2068) + choice.modelData.name + String.fromCharCode(0x2069)
                        color: "#eff0f1"
                        font.pixelSize: Math.round(14 * layoutIndicator.uiScale)
                        font.weight: choice.checked ? Font.DemiBold : Font.Normal
                        wrapMode: Text.Wrap
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: layoutIndicator.rtl ? Text.AlignRight : Text.AlignLeft
                    }
                }
                onClicked: {
                    layoutIndicator.layoutRequested(modelData.id)
                    layoutMenu.close()
                }
            }
        }
        onOpened: {
            menuView.currentIndex = Math.max(0, layoutIndicator.activeIndex)
            menuView.forceActiveFocus()
        }
        onClosed: layoutIndicator.restoreTypingFocus()
    }
}
