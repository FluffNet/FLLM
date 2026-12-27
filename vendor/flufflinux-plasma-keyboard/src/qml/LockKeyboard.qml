// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import org.kde.plasma.workspace.dbus as DBus
import org.kde.plasma.workspace.keyboardlayout as Keyboards

// KWin keeps the desktop input method alive across locks. Follow the same
// session and layout as the lock screen without exposing the greeter service.
DBus.SignalWatcher {
    id: watcher
    busType: DBus.BusType.Session
    service: "org.freedesktop.ScreenSaver"
    path: "/ScreenSaver"
    iface: "org.freedesktop.ScreenSaver"
    property int generation: 0
    property var config: ({})

    property Keyboards.KeyboardLayout keyboard: Keyboards.KeyboardLayout {
        onLayoutsListChanged: watcher.sync(true)
        onLayoutChanged: watcher.sync(false)
    }

    function sync(reload) {
        if (!GreeterLayout.locked) return;
        if (reload) config = GreeterLayout.layoutConfig();
        const layouts = keyboard.layoutsList;
        const active = keyboard.layout;
        if (active < 0 || active >= layouts.length) {
            GreeterLayout.SetProfile(0, "", 0, false);
            return;
        }
        // KWin provides the current order and localized names. Only apply
        // positional variants if the saved order still matches it.
        const ids = Array.from(layouts, l => l.shortName).join(",");
        const profile = {
            LayoutList: ids,
            VariantList: ids === config.LayoutList ? config.VariantList : "",
            Model: config.Model,
            Options: config.Options,
            Names: Array.from(layouts, l => l.longName)
        };
        if (!GreeterLayout.SetProfile(0, JSON.stringify(profile), active, true))
            GreeterLayout.SetProfile(0, "", 0, false);
    }

    function dbusActiveChanged(active) {
        ++generation;
        if (GreeterLayout.locked === active) return;
        if (!active) GreeterLayout.SetProfile(0, "", 0, false);
        GreeterLayout.locked = active;
        if (active) sync(true);
    }

    // The keyboard can be started while the session is already locked.
    Component.onCompleted: {
        const request = generation;
        DBus.SessionBus.asyncCall({
            service: service, path: path, iface: iface, member: "GetActive"
        }, reply => {
            if (request === generation) dbusActiveChanged(reply.value);
        }, () => {});
    }
}
