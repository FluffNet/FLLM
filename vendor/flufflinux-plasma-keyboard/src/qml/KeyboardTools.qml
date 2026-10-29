// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import "EmojiVariants.js" as EmojiVariants
import QtCore
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.VirtualKeyboard
import org.kde.kirigami as Kirigami
import org.kde.plasma.keyboard.lib as PlasmaKeyboard

QQC2.Popup {
    id: root
    signal hideRequested()
    property string mode: "emoji"
    property var alternatives: []
    readonly property string alphabetLabel: {
        const language = GreeterLayout.enabled ? GreeterLayout.activeLayout : InputContext.locale.split("_")[0];
        const labels = {il: "אבג", he: "אבג", ru: "АБВ", ua: "АБВ", uk: "АБВ", bg: "АБВ", ara: "أبج", ar: "أبج", gr: "ΑΒΓ", el: "ΑΒΓ"};
        return labels[language] || "ABC";
    }
    property int category: 0
    property string choiceSource: "emoji"
    property point choiceStart: Qt.point(0, 0)
    property bool dragSelecting: false
    property bool toneDragMoved: false
    property point tonePointer: Qt.point(-1, -1)
    function updateToneDrag(item, x, y) {
        if (!dragSelecting) return;
        tonePointer = tones.mapFromItem(item, x, y);
        updateToneHighlight();
    }
    function updateToneHighlight() {
        tones.currentIndex = tonePointer.x >= 0 && tonePointer.x < tones.width
            && tonePointer.y >= 0 && tonePointer.y < tones.height
            ? tones.indexAt(tonePointer.x + tones.contentX, tonePointer.y + tones.contentY) : -1;
    }
    function finishToneDrag(cancelled) {
        const selected = tones.currentIndex;
        dragSelecting = false;
        if (cancelled || selected < 0 && toneDragMoved) tonePicker.close();
        else if (selected >= 0) chooseTone(selected);
    }
    readonly property var groupHeadings: [i18n("Smileys & People"), i18n("People & Gestures"), i18n("Animals & Nature"), i18n("Food & Drink"), i18n("Activities"), i18n("Travel & Places"), i18n("Objects"), i18n("Symbols"), i18n("Flags")]
    readonly property var groupIcons: ["☺", "👋", "🐱", "🍎", "⚽", "🚗", "💡", "♥", "⚑"]
    readonly property var groupSections: GreeterLayout.emojiGroups.length ? GreeterLayout.emojiGroups : emoji.concat(["🏳️ 🏴 🏁 🚩 🏳️‍🌈 🇦🇷 🇦🇺 🇦🇹 🇧🇪 🇧🇷 🇨🇦 🇨🇱 🇨🇳 🇨🇿 🇩🇰 🇪🇬 🇫🇮 🇫🇷 🇩🇪 🇬🇷 🇭🇺 🇮🇸 🇮🇳 🇮🇩 🇮🇪 🇮🇱 🇮🇹 🇯🇵 🇰🇷 🇲🇽 🇳🇱 🇳🇿 🇳🇴 🇵🇱 🇵🇹 🇷🇺 🇸🇦 🇿🇦 🇪🇸 🇸🇪 🇨🇭 🇹🇭 🇹🇷 🇺🇦 🇦🇪 🇬🇧 🇺🇸"])
    readonly property var toneIndex: EmojiVariants.buildIndex(groupSections)
    readonly property var compactGroups: EmojiVariants.compactSections(groupSections, toneIndex)
    readonly property var headings: GreeterLayout.enabled ? groupHeadings : [i18n("Recently Used")].concat(groupHeadings)
    readonly property var categoryIcons: GreeterLayout.enabled ? groupIcons : ["◷"].concat(groupIcons)
    readonly property var sections: GreeterLayout.enabled ? compactGroups : [history.item ? history.item.recent.join(" ") : ""].concat(compactGroups)
    // Never instantiate persistent history in the login session.
    Loader {
        id: history
        active: !GreeterLayout.enabled
        sourceComponent: Item {
            property alias recent: saved.recent
            Settings { id: saved; category: "Emoji"; property var recent: [] }
        }
    }
    function toneVariants(text) { return EmojiVariants.variants(toneIndex, text); }
    function showTones(text, item) {
        const choices = toneVariants(text);
        if (choices.length < 2) return;
        choiceSource = "emoji";
        tonePicker.choices = choices;
        tones.currentIndex = -1;
        tones.contentY = 0;
        const origin = item.mapToItem(root.contentItem, 0, 0);
        tonePicker.x = Math.max(0, Math.min(root.contentItem.width - tonePicker.width, origin.x + item.width / 2 - tonePicker.width / 2));
        const above = origin.y - tonePicker.height - 4;
        tonePicker.y = Math.max(0, Math.min(root.contentItem.height - tonePicker.height, above >= 0 ? above : origin.y + item.height + 4));
        tonePicker.open();
    }
    function chooseTone(index) {
        if (!tonePicker.opened || index < 0 || index >= tonePicker.choices.length) return;
        if (choiceSource === "keys") {
            if (GreeterLayout.ready) {
                GreeterLayout.cancelCompose();
                InputContext.commit(tonePicker.choices[index]);
            }
        } else insertEmoji(tonePicker.choices[index]);
        tonePicker.close();
    }
    onClosed: { dragSelecting = false; tonePicker.close(); layoutPicker.close(); }
    onModeChanged: { dragSelecting = false; tonePicker.close(); }
    function insertEmoji(text) {
        if (!text.length || GreeterLayout.enabled && !GreeterLayout.ready) return;
        InputContext.commit(text);
        if (history.item) {
            let recent = history.item.recent.filter(value => value !== text);
            recent.unshift(text);
            history.item.recent = recent.slice(0, 48);
        }
    }
    readonly property var categories: ["☺", "👋", "🐱", "🍎", "⚽", "🚗", "💡", "♥"]
    // A bundled, offline palette. No recently-used history is retained at login.
    readonly property var emoji: [
        "😀 😃 😄 😁 😆 😅 😂 🙂 🙃 😉 😊 😇 🥰 😍 🤩 😘 😋 😛 😜 🤪 🤗 🤭 🤫 🤔 😐 😑 😶 🙄 😏 😣 😥 😮 🤐 😯 😴 😌 😎 🤓 🧐 😕 🙁 ☹️ 😟 😢 😭 😤 😠 😡 🤯 😳 🥺 😱 😨 😰 😓 🤒 🤕 🤢 🤧 🥳 🤠 🤖 👻 💩 😺 😸 😹 😻 😼 😽 🙀 😿 😾",
        "👋 🤚 🖐️ ✋ 🖖 👌 🤌 🤏 ✌️ 🤞 🤟 🤘 🤙 👈 👉 👆 👇 ☝️ 👍 👎 ✊ 👊 🤛 🤜 👏 🙌 👐 🤲 🤝 🙏 💪 🦾 👀 👂 👃 🧠 👶 🧒 👧 👦 👩 👨 🧑 👵 👴 🧕 👮 👷 👩‍💻 👨‍💻 🧑‍🚀 👩‍🚀 👨‍🚀",
        "🐶 🐱 🐭 🐹 🐰 🦊 🐻 🐼 🐨 🐯 🦁 🐮 🐷 🐸 🐵 🐔 🐧 🐦 🐤 🦆 🦅 🦉 🦇 🐺 🦄 🐝 🦋 🐌 🐞 🐢 🐍 🦎 🦖 🐙 🦑 🦀 🐠 🐬 🐳 🦈 🐘 🦒 🦘 🌵 🎄 🌲 🌳 🌴 🌱 🌿 🍀 🍁 🌷 🌹 🌺 🌸 🌻 🌼 🌍 🌞 🌙 ⭐ 🌈",
        "🍏 🍎 🍐 🍊 🍋 🍌 🍉 🍇 🍓 🫐 🍈 🍒 🍑 🥭 🍍 🥥 🥝 🍅 🥑 🍆 🥔 🥕 🌽 🌶️ 🥒 🥬 🥦 🍄 🥜 🌰 🍞 🥐 🥖 🥨 🧀 🥚 🍳 🥞 🧇 🥓 🍗 🍔 🍟 🍕 🌭 🥪 🌮 🌯 🥙 🥗 🍝 🍜 🍣 🍱 🍚 🍙 🍨 🍦 🍩 🍪 🎂 🍰 🍫 🍬 🍭 ☕ 🍵 🧃 🥛",
        "⚽ 🏀 🏈 ⚾ 🎾 🏐 🏉 🎱 🏓 🏸 🏒 🏑 🥍 🏏 ⛳ 🏹 🎣 🥊 🥋 🛹 🛼 🛷 ⛸️ 🥌 🎿 ⛷️ 🏂 🏋️ 🤸 🤺 🤾 🏌️ 🏇 🧘 🏄 🏊 🚣 🧗 🚴 🏆 🥇 🥈 🥉 🎖️ 🎮 🕹️ 🎲 ♟️ 🧩 🎨 🎭 🎤 🎧 🎼 🎹 🥁 🎷 🎸 🎻",
        "🚗 🚕 🚙 🚌 🚎 🏎️ 🚓 🚑 🚒 🚐 🛻 🚚 🚛 🚜 🛵 🏍️ 🚲 🛴 🚨 🚂 🚆 🚇 🚊 🚉 ✈️ 🛫 🛬 🚀 🛸 🚁 ⛵ 🚤 🛳️ ⚓ ⛽ 🚦 🗺️ 🗿 🗽 🗼 🏰 🏯 🏟️ 🎡 🎢 ⛲ ⛱️ 🏖️ 🏝️ 🏜️ 🌋 🗻 🏕️ ⛺ 🏠 🏡 🏢 🏥 🏫 🏛️ 🕌 🕍 ⛪",
        "⌚ 📱 💻 ⌨️ 🖥️ 🖨️ 🖱️ 💾 💿 📷 📹 🎥 📽️ 📞 ☎️ 📺 📻 🎙️ ⏰ ⏳ 🔋 🔌 💡 🔦 🕯️ 🧯 💵 💳 💎 ⚖️ 🧰 🔧 🔨 ⚙️ 🔩 🧲 🧪 🧬 🔬 🔭 💊 🩹 🚪 🛏️ 🪑 🚿 🛁 🧹 🧺 🧻 🪣 🔑 🗝️ 🎁 🎈 🎉 🎊 ✉️ 📦 📚 📖 📝 ✏️ 🖊️ 📎 📌 ✂️ 🔒 🔓",
        "❤️ 🧡 💛 💚 💙 💜 🖤 🤍 🤎 💔 ❣️ 💕 💞 💓 💗 💖 💘 💝 💟 ☮️ ✝️ ☪️ ✡️ ☯️ ☸️ 🕉️ ♻️ ✅ ❎ ❌ ❓ ❗ 💯 🔴 🟠 🟡 🟢 🔵 🟣 ⚫ ⚪ 🟤 🔺 🔻 🔶 🔷 ◼️ ◻️ 🔲 🔳 ▶️ ⏸️ ⏹️ ⏺️ ⏩ ⏪ 🔀 🔁 ➕ ➖ ✖️ ➗ ♾️ ✔️ ☑️ 🔘 🏳️ 🏴 🏁 🚩 🏳️‍🌈"
    ]
    modal: !dragSelecting
    dim: false
    focus: false
    padding: 10
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside
    background: Rectangle { visible: root.mode !== "keyChoices" && root.mode !== "layouts"; color: PlasmaKeyboard.BreezeConstants.keyboardBackgroundColor; radius: 9 }
    Connections {
        target: GreeterLayout
        function onShowTools(mode, alternatives) {
            if (root.opened && root.mode === mode) { root.close(); return; }
            root.mode = mode;
            root.alternatives = alternatives;
            root.open();
        }
        function onChanged() { root.close(); }
        function onShowLayoutMenu(x, y) {
            if (layoutPicker.opened) { root.close(); return; }
            root.mode = "layouts";
            root.choiceSource = "layouts";
            root.choiceStart = Qt.point(x, y);
            root.toneDragMoved = false;
            root.dragSelecting = true;
            layoutList.currentIndex = -1;
            root.open();
            const point = root.contentItem.mapFromItem(null, x, y);
            layoutPicker.anchorPoint = point;
            layoutPicker.open();
        }
        function onBeginChoiceDrag(choices, x, y) {
            root.mode = "keyChoices";
            root.choiceSource = "keys";
            root.choiceStart = Qt.point(x, y);
            root.toneDragMoved = false;
            root.dragSelecting = true;
            root.open();
            tonePicker.choices = choices;
            tones.currentIndex = -1;
            tones.contentY = 0;
            const point = root.contentItem.mapFromItem(null, x, y);
            tonePicker.x = Math.max(0, Math.min(root.contentItem.width - tonePicker.width, point.x - tonePicker.width / 2));
            const above = point.y - tonePicker.height - 24;
            tonePicker.y = Math.max(0, Math.min(root.contentItem.height - tonePicker.height, above >= 0 ? above : point.y + 24));
            tonePicker.open();
            root.updateToneDrag(null, x, y);
        }
        function onMoveChoiceDrag(x, y) {
            if (!root.dragSelecting || (root.choiceSource !== "keys" && root.choiceSource !== "layouts")) return;
            if (Math.abs(x - root.choiceStart.x) + Math.abs(y - root.choiceStart.y) > Qt.styleHints.startDragDistance)
                root.toneDragMoved = true;
            if (root.choiceSource === "layouts") {
                const point = layoutList.mapFromItem(null, x, y);
                layoutList.currentIndex = point.x >= 0 && point.x < layoutList.width && point.y >= 0 && point.y < layoutList.height
                    ? layoutList.indexAt(point.x + layoutList.contentX, point.y + layoutList.contentY) : -1;
            } else root.updateToneDrag(null, x, y);
        }
        function onEndChoiceDrag(cancelled) {
            if (!root.dragSelecting) return;
            if (root.choiceSource === "keys") root.finishToneDrag(cancelled);
            else if (root.choiceSource === "layouts") {
                const selected = layoutList.currentIndex;
                root.dragSelecting = false;
                if (!cancelled && selected >= 0) GreeterLayout.switchLayout(selected);
                if (cancelled || selected >= 0 || root.toneDragMoved) root.close();
            }
        }
    }
    QQC2.Popup {
        id: tonePicker
        objectName: "skinTonePicker"
        parent: root.contentItem
        property var choices: []
        readonly property int columns: Math.max(1, Math.min(6, choices.length, Math.floor((root.contentItem.width - 16) / 48)))
        width: Math.min(root.contentItem.width, Math.min(columns, choices.length) * 48 + 16)
        height: Math.min(root.contentItem.height, Math.ceil(choices.length / columns) * 48 + 16)
        padding: 8
        modal: !root.dragSelecting
        onClosed: { root.dragSelecting = false; tones.currentIndex = -1; if (root.choiceSource === "keys") root.close(); }
        dim: false
        focus: false
        closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside
        background: Rectangle {
            radius: 8
            color: PlasmaKeyboard.BreezeConstants.keyboardBackgroundColor
            border.width: 1
            border.color: PlasmaKeyboard.BreezeConstants.keySmallTextColor
        }
        contentItem: GridView {
            id: tones
            clip: true
            interactive: !root.dragSelecting
            currentIndex: -1
            model: tonePicker.choices
            cellWidth: width / tonePicker.columns
            cellHeight: 48
            boundsBehavior: Flickable.StopAtBounds
            Kirigami.WheelHandler { target: root.dragSelecting ? null : tones; blockTargetWheel: true; scrollFlickableTarget: true }
            QQC2.ScrollBar.vertical: QQC2.ScrollBar {}
            delegate: QQC2.ItemDelegate {
                required property string modelData
                required property int index
                objectName: "tone-" + modelData
                highlighted: index === tones.currentIndex
                width: tones.cellWidth
                height: tones.cellHeight
                focusPolicy: Qt.NoFocus
                contentItem: Text { text: modelData; color: PlasmaKeyboard.BreezeConstants.keyTextColor; font.pixelSize: root.choiceSource === "keys" && root.mode === "keyChoices" ? 28 : 34; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                onClicked: root.chooseTone(index)
            }
        }
    }
    QQC2.Popup {
        id: layoutPicker
        property point anchorPoint: Qt.point(0, 0)
        x: Math.max(0, Math.min(root.contentItem.width - width, anchorPoint.x - width / 2))
        y: Math.max(0, Math.min(root.contentItem.height - height, anchorPoint.y - height - 24))
        parent: root.contentItem
        width: Math.min(320, root.contentItem.width)
        height: Math.min(root.contentItem.height, layoutList.contentHeight + 12)
        padding: 6
        modal: !root.dragSelecting
        dim: false
        focus: false
        closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside
        onClosed: if (root.mode === "layouts") root.close()
        background: Rectangle {
            color: PlasmaKeyboard.BreezeConstants.keyboardBackgroundColor
            radius: 6
            border.width: 1
            border.color: Qt.rgba(0.5, 0.5, 0.5, 0.5)
        }
        contentItem: ListView {
            id: layoutList
            currentIndex: -1
            interactive: !root.dragSelecting
            clip: true
            model: GreeterLayout.names
            boundsBehavior: Flickable.StopAtBounds
            Kirigami.WheelHandler { target: root.dragSelecting ? null : layoutList; blockTargetWheel: true; scrollFlickableTarget: true }
            QQC2.ScrollBar.vertical: QQC2.ScrollBar {}
            delegate: QQC2.ItemDelegate {
                required property string modelData
                required property int index
                width: layoutList.width
                implicitHeight: Math.max(44, contentItem.implicitHeight + 12)
                focusPolicy: Qt.NoFocus
                highlighted: index === (root.dragSelecting ? layoutList.currentIndex : GreeterLayout.active)
                contentItem: Text {
                    text: (index === GreeterLayout.active ? "✓ " : "") + modelData
                    color: PlasmaKeyboard.BreezeConstants.keyTextColor
                    wrapMode: Text.Wrap
                    horizontalAlignment: Qt.application.layoutDirection === Qt.RightToLeft ? Text.AlignRight : Text.AlignLeft
                    verticalAlignment: Text.AlignVCenter
                }
                onClicked: { GreeterLayout.switchLayout(index); root.close(); }
            }
        }
    }
    Timer {
        interval: 50
        repeat: true
        running: root.dragSelecting && tonePicker.opened && tones.contentHeight > tones.height
        onTriggered: {
            const step = root.tonePointer.y < 12 ? -12 : root.tonePointer.y > tones.height - 12 ? 12 : 0;
            tones.contentY = Math.max(0, Math.min(tones.contentHeight - tones.height, tones.contentY + step));
            root.updateToneHighlight();
        }
    }
    contentItem: ColumnLayout {
        LayoutMirroring.enabled: false
        LayoutMirroring.childrenInherit: true
        spacing: 4
        ListView {
            id: emojiSections
            objectName: "emojiSections"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.mode === "emoji"
            clip: true
            interactive: !root.dragSelecting
            orientation: ListView.Horizontal
            layoutDirection: Qt.LeftToRight
            spacing: 4
            readonly property int rows: Math.max(2, Math.min(5, Math.floor((height - 24) / 38)))
            readonly property real cell: (height - 24) / rows
            readonly property var columnModel: {
                let columns = [];
                root.sections.forEach((section, group) => {
                    const entries = section.split(" ").filter(value => value.length > 0);
                    for (let start = 0; start < Math.max(1, entries.length); start += rows)
                        columns.push({group: group, heading: start === 0 ? root.headings[group] : "", entries: entries.slice(start, start + rows)});
                });
                return columns;
            }
            function goToGroup(group) {
                const column = columnModel.findIndex(entry => entry.group === group);
                if (column >= 0) positionViewAtIndex(column, ListView.Beginning);
            }
            model: columnModel
            boundsBehavior: Flickable.StopAtBounds
            Kirigami.WheelHandler { target: root.dragSelecting ? null : emojiSections; blockTargetWheel: true; scrollFlickableTarget: true }
            onMovementStarted: tonePicker.close()
            onContentXChanged: {
                const current = indexAt(contentX + 2, height / 2);
                if (current >= 0 && current < columnModel.length) root.category = columnModel[current].group;
            }
            delegate: Column {
                required property var modelData
                width: Math.max(48, emojiSections.cell)
                height: emojiSections.height
                spacing: 4
                QQC2.Label {
                    text: modelData.heading
                    horizontalAlignment: Text.AlignLeft
                    width: Math.min(280, emojiSections.width)
                    height: 20
                    font.bold: true
                    opacity: 0.65
                    elide: Text.ElideRight
                }
                Repeater {
                    model: parent.modelData.entries
                    QQC2.ItemDelegate {
                        id: emojiButton
                        required property string modelData
                        objectName: "emoji-" + modelData
                        property bool held: false
                        readonly property bool hasTones: root.toneVariants(modelData).length > 1
                        width: parent.width
                        height: emojiSections.cell
                        focusPolicy: Qt.NoFocus
                        contentItem: Text { text: modelData; color: PlasmaKeyboard.BreezeConstants.keyTextColor; font.pixelSize: root.choiceSource === "keys" && root.mode === "keyChoices" ? 28 : 34; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                        MouseArea {
                            id: emojiPointer
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton
                            preventStealing: emojiButton.held
                            property point startPoint
                            onPressed: mouse => {
                                emojiButton.held = false;
                                startPoint = Qt.point(mouse.x, mouse.y);
                            }
                            onPressAndHold: mouse => {
                                if (!emojiButton.hasTones) return;
                                emojiButton.held = true;
                                root.dragSelecting = true;
                                root.toneDragMoved = false;
                                root.showTones(emojiButton.modelData, emojiButton);
                                root.updateToneDrag(emojiPointer, mouse.x, mouse.y);
                            }
                            onPositionChanged: mouse => {
                                if (!pressed || !emojiButton.held || !root.dragSelecting) return;
                                if (Math.abs(mouse.x - startPoint.x) + Math.abs(mouse.y - startPoint.y) > Qt.styleHints.startDragDistance)
                                    root.toneDragMoved = true;
                                root.updateToneDrag(emojiPointer, mouse.x, mouse.y);
                            }
                            onReleased: mouse => {
                                if (!emojiButton.held || !root.dragSelecting) return;
                                root.updateToneDrag(emojiPointer, mouse.x, mouse.y);
                                root.finishToneDrag(false);
                            }
                            onCanceled: {
                                if (emojiButton.held && root.dragSelecting) root.finishToneDrag(true);
                            }
                            onClicked: if (!emojiButton.held) root.insertEmoji(emojiButton.modelData)
                        }
                        Text {
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.margins: 3
                            text: "▾"
                            font.pixelSize: 10
                            color: emojiButton.palette.buttonText
                            opacity: 0.6
                            visible: emojiButton.hasTones
                        }
                    }
                }
            }
        }
        GridView {
            id: alternativesGrid
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.mode === "alternatives"
            clip: true
            cellWidth: 64
            cellHeight: 52
            model: root.alternatives
            boundsBehavior: Flickable.StopAtBounds
            Kirigami.WheelHandler { target: alternativesGrid; blockTargetWheel: true; scrollFlickableTarget: true }
            QQC2.ScrollBar.vertical: QQC2.ScrollBar {}
            delegate: QQC2.ItemDelegate {
                required property string modelData
                width: 64
                height: 52
                text: modelData
                font.pixelSize: 27
                focusPolicy: Qt.NoFocus
                onClicked: { if (GreeterLayout.ready) InputContext.commit(modelData); root.close(); }
            }
        }
        RowLayout {
            visible: root.mode !== "keyChoices" && root.mode !== "layouts"
            layoutDirection: Qt.LeftToRight
            Layout.fillWidth: true
            spacing: 2
            QQC2.ToolButton {
                text: root.alphabetLabel
                font.bold: true
                Layout.preferredWidth: 80
                Layout.minimumWidth: 80
                Layout.fillWidth: false
                Layout.preferredHeight: 44
                focusPolicy: Qt.NoFocus
                onClicked: root.close()
            }
            Repeater {
                model: root.mode === "emoji" ? root.categoryIcons : []
                QQC2.ToolButton {
                    id: categoryButton
                    required property string modelData
                    required property int index
                    text: modelData
                    Layout.fillWidth: true
                    Layout.minimumWidth: 28
                    Layout.preferredHeight: 36
                    Layout.minimumHeight: 36
                    Layout.maximumHeight: 36
                    Layout.alignment: Qt.AlignVCenter
                    implicitWidth: 44
                    contentItem: Text {
                        text: categoryButton.text
                        font.pixelSize: 21
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        color: categoryButton.palette.buttonText
                    }
                    background: Rectangle {
                        radius: 6
                        color: "transparent"
                        border.width: 1
                        border.color: categoryButton.checked || categoryButton.hovered || categoryButton.down
                            ? categoryButton.palette.highlight : "transparent"
                    }
                    focusPolicy: Qt.NoFocus
                    checked: root.category === index
                    Accessible.name: root.headings[index]
                    onClicked: { emojiSections.goToGroup(index); root.category = index; }
                }
            }
            QQC2.ToolButton {
                id: spaceButton
                text: i18n("Space")
                Layout.preferredWidth: Math.min(244, root.width * 0.2)
                background: Rectangle {
                    radius: 6
                    color: spaceButton.down ? Qt.rgba(1, 1, 1, 0.15) : spaceButton.hovered ? Qt.rgba(1, 1, 1, 0.07) : "transparent"
                    border.width: 1
                    border.color: Qt.rgba(spaceButton.palette.buttonText.r, spaceButton.palette.buttonText.g, spaceButton.palette.buttonText.b, 0.5)
                }
                Layout.fillWidth: false
                focusPolicy: Qt.NoFocus
                onClicked: InputContext.inputEngine.virtualKeyClick(Qt.Key_Space, " ", 0)
            }
            QQC2.ToolButton {
                icon.name: "edit-clear-symbolic"
                Layout.preferredWidth: 64
                Layout.minimumHeight: 44
                icon.width: 24
                icon.height: 24
                Accessible.name: i18n("Backspace")
                focusPolicy: Qt.NoFocus
                onClicked: InputContext.inputEngine.virtualKeyClick(Qt.Key_Backspace, "", 0)
            }
            QQC2.ToolButton {
                Layout.preferredWidth: 64
                Layout.minimumHeight: 44
                contentItem: Item {
                    implicitWidth: 28
                    implicitHeight: 28
                    Kirigami.Icon {
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: 4
                        width: 28
                        height: 28
                        source: "input-keyboard-virtual-hide-symbolic"
                    }
                }
                Accessible.name: i18n("Hide Keyboard")
                focusPolicy: Qt.NoFocus
                onClicked: { root.close(); root.hideRequested(); }
            }
        }
    }
}
