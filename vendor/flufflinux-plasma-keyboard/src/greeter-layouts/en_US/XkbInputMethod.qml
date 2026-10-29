// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.VirtualKeyboard as VKB
VKB.InputMethod {
    function inputModes(locale) { return [VKB.InputEngine.InputMode.Latin]; }
    function setInputMode(locale, mode) { return true; }
    function setTextCase(textCase) { return true; }
    function selectionLists() { return []; }
    function reset() { GreeterLayout.cancelCompose(); }
    function update() {}
    function keyEvent(key, text, modifiers) {
        if (!GreeterLayout.ready) return true;
        if (key >= 0x02000000 && key <= 0x020001ff || key === Qt.Key_Space) {
            const result = GreeterLayout.typeKey(key === Qt.Key_Space ? GreeterLayout.keycode("SPCE") : key,
                Boolean(modifiers & Qt.ShiftModifier));
            if (result.length) inputContext.commit(result);
            return true;
        }
        if (key === Qt.Key_Backspace && GreeterLayout.cancelCompose()) return true;
        if (text.length && key < 0x01000000) { inputContext.commit(text); return true; }
        return false;
    }
}
