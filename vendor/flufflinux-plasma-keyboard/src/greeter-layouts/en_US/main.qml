// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts
import QtQuick.VirtualKeyboard
import QtQuick.VirtualKeyboard.Components
KeyboardLayout {
    objectName: "fllmXkbLayout"
    inputMode: InputEngine.InputMode.Latin
    inputMethod: XkbInputMethod {}
    keyWeight: 160
    KeyboardRow {
        XkbKey { position: "AD01"; secondary: "1" }
        XkbKey { position: "AD02"; secondary: "2" }
        XkbKey { position: "AD03"; secondary: "3" }
        XkbKey { position: "AD04"; secondary: "4" }
        XkbKey { position: "AD05"; secondary: "5" }
        XkbKey { position: "AD06"; secondary: "6" }
        XkbKey { position: "AD07"; secondary: "7" }
        XkbKey { position: "AD08"; secondary: "8" }
        XkbKey { position: "AD09"; secondary: "9" }
        XkbKey { position: "AD10"; secondary: "0" }
        XkbKey { position: "AD11"; secondary: "[" }
        XkbKey { position: "AD12"; secondary: "]" }
        BackspaceKey { weight: 200 }
    }
    KeyboardRow {
        FillerKey { weight: 80 }
        XkbKey { position: "AC01"; secondary: "@" }
        XkbKey { position: "AC02"; secondary: "#" }
        XkbKey { position: "AC03"; secondary: "$" }
        XkbKey { position: "AC04"; secondary: "&" }
        XkbKey { position: "AC05"; secondary: "*" }
        XkbKey { position: "AC06"; secondary: "(" }
        XkbKey { position: "AC07"; secondary: ")" }
        XkbKey { position: "AC08"; secondary: "'" }
        XkbKey { position: "AC09"; secondary: "\"" }
        XkbKey { position: "AC10"; secondary: ";" }
        XkbKey { position: "AC11"; secondary: "\\" }
        EnterKey { weight: 260 }
    }
    KeyboardRow {
        ShiftKey { weight: 180 }
        XkbKey { position: "AB01"; secondary: "%" }
        XkbKey { position: "AB02"; secondary: "-" }
        XkbKey { position: "AB03"; secondary: "+" }
        XkbKey { position: "AB04"; secondary: "=" }
        XkbKey { position: "AB05"; secondary: "/" }
        XkbKey { position: "AB06"; secondary: ":" }
        XkbKey { position: "AB07"; secondary: ";" }
        XkbKey { position: "AB08"; secondary: "!" }
        XkbKey { position: "AB09"; secondary: "?" }
        XkbKey { position: "AB10"; secondary: "_" }
        ShiftKey { weight: 180 }
    }
    KeyboardRow {
        SymbolModeKey { weight: 90; Layout.fillWidth: false }
        ToolKey { text: "☺"; mode: "emoji"; weight: 80; Layout.fillWidth: false }
        ToolKey { text: "🌐"; mode: "layouts"; visible: GreeterLayout.names.length > 1; weight: 80; Layout.fillWidth: false }
        SpaceKey {}
        HideKeyboardKey { weight: 100; Layout.fillWidth: false }
    }
}
