#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Exercise the staged lock screen on two virtual outputs, never on the desktop.
set -euo pipefail
cd "$(dirname "$0")/../.."
cycles=${1:-40}
[[ $cycles =~ ^[1-9][0-9]*$ ]] || exit 2
tmp=$(mktemp -d)
# Private portal services can take a moment to release their FUSE mounts.
cleanup() {
    for attempt in {1..20}; do
        if rm -rf --one-file-system -- "$tmp" 2>/dev/null; then return; fi
        sleep 0.1
    done
    rm -rf --one-file-system -- "$tmp"
}
trap cleanup EXIT
export HOME="$tmp" XDG_CONFIG_HOME="$tmp/config" XDG_CACHE_HOME="$tmp/cache"
export XDG_RUNTIME_DIR="$tmp" XDG_STATE_HOME="$tmp/state" XDG_DATA_HOME="$tmp/data"
export QML_IMPORT_PATH="$PWD/fakeroot/usr/lib/qt6/qml"
export XDG_DATA_DIRS="$PWD/fakeroot/usr/share:/usr/share"
unset DISPLAY XDG_SESSION_ID DBUS_SESSION_BUS_ADDRESS WAYLAND_SOCKET
export WAYLAND_DISPLAY=wayland-fllm-test XDG_SESSION_TYPE=wayland LANG=en_US.UTF-8
export LIBGL_ALWAYS_SOFTWARE=1 QT_FORCE_STDERR_LOGGING=1 KWIN_EFFECTS_FORCE_ANIMATIONS=1
conf=fakeroot/usr/lib/systemd/user/plasma-kwin_wayland.service.d/50-fllm.conf
export PLASMA_DEFAULT_SHELL
PLASMA_DEFAULT_SHELL=$(sed -n 's/^Environment=PLASMA_DEFAULT_SHELL=//p' "$conf")
[[ $PLASMA_DEFAULT_SHELL == org.flufflinux.fllm ]]
if grep -q 'QSG_RENDER_LOOP' "$conf"; then
    echo "The locker must leave KWin's render loop alone" >&2
    exit 1
fi
unset QSG_RENDER_LOOP
export QT_LOGGING_RULES='qt.scenegraph.general=true;qt.scenegraph.renderloop=false'
export QT_MESSAGE_PATTERN='[%{pid}] %{category}: %{message}'
shells=$XDG_DATA_HOME/plasma/shells
mkdir -p "$shells"
cp -R "fakeroot/usr/share/plasma/shells/$PLASMA_DEFAULT_SHELL" "$shells/"
sed -i -e '/^import QtQuick$/a import QtTest' -e '/^    id: root$/r tests/lockscreen/DisplayProbe.qml' \
    "$shells/$PLASMA_DEFAULT_SHELL/contents/lockscreen/LockScreen.qml"

dbus-run-session -- bash -eu -s -- "$cycles" <<'SESSION'
set -o pipefail
kwin_wayland --virtual --width 1280 --height 800 --output-count 2 --socket "$WAYLAND_DISPLAY" >"$HOME/kwin.log" 2>&1 &
kwin=$!
trap 'kill "$kwin" 2>/dev/null || true; wait "$kwin" || true' EXIT
trap 'tail -30 "$HOME/kwin.log" >&2' ERR
sleep 3
export QT_QPA_PLATFORM=wayland
screen() { busctl --address="$DBUS_SESSION_BUS_ADDRESS" call org.freedesktop.ScreenSaver /ScreenSaver org.freedesktop.ScreenSaver "$1"; }
effects() { busctl --address="$DBUS_SESSION_BUS_ADDRESS" get-property org.kde.KWin /Effects org.kde.kwin.Effects "$1"; }
check_locked() {
    [[ $(screen GetActive) == "b true" ]]
    kill -0 "$locker"
}
check_effects() {
    local active
    active=$(effects activeEffects)
    if [[ $active != 'as 0' ]]; then echo "Active effects: $active" >&2; return 1; fi
}
rss() { awk '/^VmRSS:/ {print $2}' "/proc/$1/status"; }
sample() {
    check_locked
    local memory views
    memory=$(rss "$locker")
    views=$(grep -c FLLM_VIEW "$HOME/kwin.log")
    echo "$1 $memory $(rss "$kwin") $views"
    # Stop the test early on a runaway process.
    (( memory < 1080000 ))
}
effects loadedEffects
screen Lock
sleep 2
locker=$(pgrep -P "$kwin" -x kscreenlocker_g)
grep -F "[$locker] qt.scenegraph.general: basic render loop" "$HOME/kwin.log"
echo 'cycle locker_KiB kwin_KiB views'
check_effects
sample 0
# Confirm the private KWin outputs before changing any priorities.
[[ $WAYLAND_DISPLAY == wayland-fllm-test && -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ]]
kscreen-doctor -o >"$HOME/outputs" 2>&1
grep -q Virtual-0 "$HOME/outputs"
grep -q Virtual-1 "$HOME/outputs"
check_display() {
    local name=$1 mode=$2
    for attempt in {1..40}; do
        if [[ $(grep -F "FLLM_DISPLAY $name " "$HOME/kwin.log" | tail -1) == *" $mode" ]]; then
            check_locked
            return
        fi
        sleep 0.1
    done
    echo "Expected $name to show $mode" >&2
    return 1
}
kscreen-doctor output.Virtual-0.priority.1 output.Virtual-1.priority.2 > /dev/null
check_display Virtual-0 unlock
check_display Virtual-1 clock
kscreen-doctor output.Virtual-0.priority.2 output.Virtual-1.priority.1 > /dev/null
check_display Virtual-1 unlock
check_display Virtual-0 clock
for ((i=1; i<=$1; i++)); do
    kscreen-doctor output.Virtual-1.disable > /dev/null
    if (( i == 1 )); then check_display Virtual-0 unlock; fi
    check_effects
    sleep 0.15
    kscreen-doctor output.Virtual-1.enable > /dev/null
    check_effects
    sleep 0.25
    if (( i % 5 == 0 )); then sample "$i"; fi
done
kscreen-doctor output.Virtual-0.priority.1 output.Virtual-1.priority.2 > /dev/null
check_display Virtual-0 unlock
check_display Virtual-1 clock
sleep 8
sample settled
[[ $(grep -c FLLM_VIEW "$HOME/kwin.log") == $(( $1 + 2 )) ]]
if grep -E 'falling back|Binding loop|ReferenceError|TypeError|Unable to assign|ShaderEffectSource: sourceItem and ShaderEffectSource' "$HOME/kwin.log"; then exit 1; fi
SESSION
