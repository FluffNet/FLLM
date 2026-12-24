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
export PLASMA_DEFAULT_SHELL QSG_RENDER_LOOP
PLASMA_DEFAULT_SHELL=$(sed -n 's/^Environment=PLASMA_DEFAULT_SHELL=//p' "$conf")
QSG_RENDER_LOOP=$(sed -n 's/^Environment=QSG_RENDER_LOOP=//p' "$conf")
[[ $PLASMA_DEFAULT_SHELL == org.flufflinux.fllm && $QSG_RENDER_LOOP == basic ]]
shells=$XDG_DATA_HOME/plasma/shells
mkdir -p "$shells"
cp -R "fakeroot/usr/share/plasma/shells/$PLASMA_DEFAULT_SHELL" "$shells/"
ln -s /usr/share/plasma/shells/org.kde.plasma.desktop "$shells/"
sed -i '/^    id: root$/a\    Component.onCompleted: console.log("FLLM_VIEW", root.objectName)' \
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
echo 'cycle locker_KiB kwin_KiB views'
check_effects
sample 0
for ((i=1; i<=$1; i++)); do
    kscreen-doctor output.Virtual-1.disable > /dev/null
    check_effects
    sleep 0.15
    kscreen-doctor output.Virtual-1.enable > /dev/null
    check_effects
    sleep 0.25
    if (( i % 5 == 0 )); then sample "$i"; fi
done
sleep 8
sample settled
[[ $(grep -c FLLM_VIEW "$HOME/kwin.log") == $(( $1 + 2 )) ]]
if grep -E 'falling back|Binding loop|ReferenceError|TypeError|Unable to assign' "$HOME/kwin.log"; then exit 1; fi
SESSION
