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
# Exercise the fork's built-in default, including non-systemd launches.
unset PLASMA_DEFAULT_SHELL
shell=org.flufflinux.fllm
locker="$stage/lib/kscreenlocker_greet"
test -x "$locker"
shells="$XDG_DATA_HOME/plasma/shells"
mkdir -p "$shells"
cp -R "$stage/share/plasma/shells/$shell" "$shells/"
ui="$shells/$shell/contents/lockscreen"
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
        timeout -k 2 3 "$locker" --testing --immediateLock >"$tmp/log" 2>&1 || result=$?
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

# Simulate FNRDP leaving the physical seat on the login screen. Replace
# only the logind and marker inputs of this private copy, keeping real PAM
# prompts and the real password field. Never submit the synthetic input.
sed -i -e 's/loginSession.properties.Active/testSeatActive/g' \
    -e 's/Fllm.LockSession.remoteConnected(loginName)/testConnected/' \
    -e '/^import QtQuick$/a import QtTest' \
    -e '/^    id: root$/r tests/lockscreen/RemoteProbe.qml' "$ui/FllmScreen.qml"
mv "$ui/FllmScreen.qml" "$ui/LockScreen.qml"
result=0
LC_ALL=en_US.UTF-8 timeout -k 2 7 "$locker" --testing --immediateLock >"$tmp/log" 2>&1 || result=$?
if [[ $result != 124 ]] || ! grep -Fq "FLLM remote prompt passed" "$tmp/log" ||
   grep -Eq 'falling back|Binding loop|ReferenceError|TypeError|Unable to assign' "$tmp/log"; then
    cat "$tmp/log" >&2
    exit 1
fi
echo "FLLM remote prompt passed"
