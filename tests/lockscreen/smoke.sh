#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Run after make fakeroot on Plasma 6.8. Never touch the active display or session bus.
set -euo pipefail
cd "$(dirname "$0")/../.."
stage=$PWD/fakeroot/usr
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
export HOME="$tmp" XDG_CONFIG_HOME="$tmp/config" XDG_CACHE_HOME="$tmp/cache"
export XDG_RUNTIME_DIR="$tmp" XDG_STATE_HOME="$tmp/state" XDG_DATA_HOME="$tmp/data"
export DBUS_SESSION_BUS_ADDRESS="unix:path=$tmp/no-session-bus"
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_FORCE_STDERR_LOGGING=1
export QML_IMPORT_PATH="$PWD/fakeroot/usr/lib/qt6/qml"
export XDG_DATA_DIRS="$stage/share:/usr/share"
export PLASMA_DEFAULT_SHELL
PLASMA_DEFAULT_SHELL=$(sed -n 's/^Environment=PLASMA_DEFAULT_SHELL=//p' \
    "$stage/lib/systemd/user/plasma-kwin_wayland.service.d/50-fllm.conf")
test "$PLASMA_DEFAULT_SHELL" = org.flufflinux.fllm
shells="$XDG_DATA_HOME/plasma/shells"
mkdir -p "$shells"
cp -R "$stage/share/plasma/shells/$PLASMA_DEFAULT_SHELL" "$shells/"
ln -s /usr/share/plasma/shells/org.kde.plasma.desktop "$shells/"
ui="$shells/$PLASMA_DEFAULT_SHELL/contents/lockscreen"
mv "$ui/LockScreen.qml" "$ui/FllmScreen.qml"
cp tests/lockscreen/LockScreen.qml "$ui/"
# Outside a graphical logind session the locker falls back to interactive use.
active=$(busctl --system get-property org.freedesktop.login1 /org/freedesktop/login1/session/auto \
    org.freedesktop.login1.Session Active 2>/dev/null || true)
for locale in en_US he_IL pa_PK ur_IN; do
    expected=LTR
    if [[ $locale != en_US ]]; then expected=RTL; fi
    result=0
    LC_ALL="$locale.UTF-8" LANGUAGE="$locale:${locale%_*}" \
        timeout -k 2 3 /usr/lib/kscreenlocker_greet --testing --immediateLock >"$tmp/log" 2>&1 || result=$?
    # The locker must still be running and locked when timeout fires.
    if [[ $result != 124 ]] || ! grep -Fq "FLLM lock smoke passed $expected" "$tmp/log" ||
       grep -Eq 'falling back|Binding loop|ReferenceError|TypeError|Unable to assign' "$tmp/log"; then
        cat "$tmp/log" >&2
        exit 1
    fi
    if [[ $active == "b true" ]]; then
        grep -F "FLLM authentication ready before input and after Escape" "$tmp/log" || {
            cat "$tmp/log" >&2
            exit 1
        }
    fi
    echo "FLLM lock smoke passed ($locale)"
done
