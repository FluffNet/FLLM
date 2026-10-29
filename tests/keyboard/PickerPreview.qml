// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import "../../src/frontend/greeter/qml" as Fllm

ApplicationWindow {
    id: window
    visible: true
    width: Qt.application.arguments.some(a => a.includes("portrait")) ? 360 : compact ? 480 : 800
    height: Qt.application.arguments.some(a => a.includes("portrait")) ? 640 : compact ? 360 : 500
    property bool compact: Qt.application.arguments.some(a => a.includes("compact"))
    color: "#35363b"
    property bool rtl: Qt.application.arguments.some(a => a.includes("-rtl"))
    property string prefix: "/tmp/fllm-picker-" + (rtl ? "rtl" : "ltr") + "-" + width
    LayoutMirroring.enabled: rtl
    LayoutMirroring.childrenInherit: true
    signal captureRequested(string path)
    signal verifyRequested()
    Item {
      id: surface
      anchors.fill: parent
      Kirigami.Theme.inherit: false
      Kirigami.Theme.textColor: "white"
      TextField {
          id: password
          objectName: "test-password"
          opacity: 0
          text: "unchanged test content"
          onAccepted: { throw new Error("Menu submitted the password"); }
      }
    Fllm.KeyboardIndicator {
        id: picker
        x: window.rtl ? window.width - width - 16 : 16
        y: window.height - height - 16
        width: implicitWidth
        height: implicitHeight
        rtl: window.rtl
        activeIndex: 0
        popupAvailableWidth: window.width - 32
        popupAvailableHeight: y - 16
        popupHorizontalOffset: Math.max(16 - x, Math.min(rtl ? width - menu.width : 0, window.width - 16 - x - menu.width))
        layouts: [
            {id:"0",name:"U.S. English (QWERTY)"},
            {id:"1",name:"Hebrew"},
            {id:"2",name:"עברית"},
            {id:"3",name:"العربية (AZERTY)"},
            {id:"4",name:"Français (AZERTY, variante internationale avec touches mortes)"},
            {id:"5",name:"Deutsch (QWERTZ, erweiterte Belegung ohne Akzenttasten)"},
            {id:"6",name:"Русский (фонетическая раскладка)"}
        ]
        onLayoutRequested: id => activeIndex = Number(id)
        onRestoreTypingFocus: password.forceActiveFocus()
    }
    }
    Timer {
        interval: 300; running: true
        onTriggered: {
            if (picker.width !== 252 || picker.height !== 64) throw new Error("Incorrect button size");
            picker.activeIndex = 1;
            if (picker.width !== 252) throw new Error("Hebrew changed button width");
            captureRequested(window.prefix + "-button.png");
            picker.clicked();
            captureMenu.start();
        }
    }
    Timer {
        id: captureMenu
        interval: 300
        onTriggered: {
            const left = picker.x + picker.menu.x;
            const top = picker.y + picker.menu.y;
            if (left < 0 || left + picker.menu.width > window.width || top < 0) throw new Error("Popup out of bounds");
            captureRequested(window.prefix + "-menu.png");
            console.log("PASS picker geometry",window.width,window.height,"RTL",window.rtl);
            verifyRequested();
            Qt.quit();
        }
    }
}
