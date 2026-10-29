// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.VirtualKeyboard
import QtQuick.VirtualKeyboard.Components
import org.kde.kirigami as Kirigami
import org.kde.plasma.keyboard.lib as PlasmaKeyboard
FlickKey {
    id: root
    property string mode
    property bool held: false
    keyType: mode === "layouts" ? QtVirtualKeyboard.KeyType.FlickKey : QtVirtualKeyboard.KeyType.Key
    alternativeKeys: ""
    functionKey: true
    noKeyEvent: true
    keyPanelDelegate: toolPanel
    onActiveChanged: {
        holdTimer.stop();
        if (active) {
            held = false;
            if (mode === "layouts") holdTimer.start();
        } else if (held) GreeterLayout.endChoiceDrag(true);
    }
    function scenePoint(x, y) {
        let layout = root.parent;
        while (layout && layout.objectName !== "fllmXkbLayout") layout = layout.parent;
        return layout ? layout.mapToItem(null, x, y) : root.mapToItem(null, width / 2, height / 2);
    }
    function update(x, y) {
        if (!held || mode !== "layouts") return;
        const point = scenePoint(x, y);
        GreeterLayout.moveChoiceDrag(point.x, point.y);
    }
    onClicked: {
        if (held) { GreeterLayout.endChoiceDrag(false); return; }
        if (mode === "layouts") GreeterLayout.switchLayout((GreeterLayout.active + 1) % GreeterLayout.names.length);
        else GreeterLayout.showTools(mode, []);
    }
    Timer {
        id: holdTimer
        interval: 250
        onTriggered: {
            if (!root.active) return;
            root.held = true;
            const point = root.mapToItem(null, root.width / 2, root.height / 2);
            GreeterLayout.showLayoutMenu(point.x, point.y);
        }
    }
    Component {
        id: toolPanel
        PlasmaKeyboard.BreezeKeyPanel {
            Item {
                Text {
                    anchors.centerIn: parent
                    visible: root.mode === "emoji"
                    text: "☺\uFE0E"
                    font.pixelSize: Math.min(parent.width * 0.45, parent.height * 0.55) * 1.3
                    color: PlasmaKeyboard.BreezeConstants.keyTextColor
                }
                Kirigami.Icon {
                    anchors.centerIn: parent
                    width: Math.min(parent.width * 0.45, parent.height * 0.55) * 1.3
                    height: width
                    visible: root.mode === "layouts"
                    source: "globe-symbolic"
                    isMask: true
                    color: PlasmaKeyboard.BreezeConstants.keyTextColor
                }
            }
        }
    }
}
