// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.VirtualKeyboard
import QtQuick.VirtualKeyboard.Components
FlickKey {
    id: root
    required property string position
    property string secondary: ""
    property bool held: false
    readonly property int revision: GreeterLayout.revision
    readonly property string primary: { revision; return GreeterLayout.label(position, InputContext.shift || InputContext.capsLock); }
    readonly property int primaryKey: { revision; return GreeterLayout.keycode(position); }
    __key: primaryKey
    __text: primary
    text: primary
    key: primaryKey
    displayText: text
    smallText: secondary
    smallTextVisible: secondary.length > 0
    noKeyEvent: held
    alternativeKeys: ""
    flickLeft: ""
    flickTop: ""
    flickRight: ""
    flickBottom: secondary
    onPrimaryChanged: { if (!active) { text = primary; key = primaryKey; } }
    onActiveChanged: {
        holdTimer.stop();
        if (active) { held = false; holdTimer.start(); }
        else if (held) GreeterLayout.endChoiceDrag(true);
        key = primaryKey;
        text = primary;
    }
    function scenePoint(x, y) {
        let layout = root.parent;
        while (layout && layout.objectName !== "fllmXkbLayout") layout = layout.parent;
        return layout ? layout.mapToItem(null, x, y) : root.mapToItem(null, width / 2, height / 2);
    }
    onClicked: if (held) GreeterLayout.endChoiceDrag(false)
    function update(x, y) {
        if (held) {
            const point = scenePoint(x, y);
            GreeterLayout.moveChoiceDrag(point.x, point.y);
            return;
        }
        if (y - pt1.y > Math.max(16, height * 0.28) && Math.abs(x - pt1.x) < width && secondary.length) {
            holdTimer.stop();
            key = secondary.charCodeAt(0);
            text = secondary;
        }
    }
    Timer {
        id: holdTimer
        interval: 500
        onTriggered: {
            if (!root.active || !GreeterLayout.ready) return;
            const accents = ({a:"à á â ä æ ã å ā",e:"è é ê ë ē",i:"ì í î ï ī",o:"ò ó ô ö œ õ ø ō",u:"ù ú û ü ū",c:"ç ć č",n:"ñ ń",s:"ß ś š",y:"ÿ ý",z:"ź ż ž"});
            let choices = [];
            if (root.secondary.length) choices.push(root.secondary);
            const variants = accents[root.primary.toLowerCase()];
            if (variants) choices = choices.concat((InputContext.uppercase ? variants.toUpperCase() : variants).split(" "));
            if (!choices.length) return;
            root.held = true;
            InputContext.inputEngine.virtualKeyCancel();
            const point = root.scenePoint(root.pt1.x, root.pt1.y);
            GreeterLayout.beginChoiceDrag(choices, point.x, point.y);
        }
    }
}
