#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Exercise the complete replacement in a disposable mount namespace. No sudo.
set -euo pipefail
cd "$(dirname "$0")/../.."
stage=$PWD/fakeroot/usr
metadata=$PWD/fakeroot/.PKGINFO
export LC_ALL=C
grep -qx 'conflict = kscreenlocker' "$metadata"
grep -qx 'replaces = kscreenlocker' "$metadata"
release=$(sed -n 's/^pkgver = //p' .PKGINFO)
grep -Fqx "pkgver = $release" "$metadata"
for name in plasma-keyboard flufflinux-plasma-keyboard kscreenlocker flufflinux-kscreenlocker; do
    [[ $(grep -E "^provides = $name(=|$)" "$metadata") == "provides = $name=$release" ]]
done
grep -Fq "<release version=\"$release\"" "$stage/share/metainfo/org.kde.plasma.keyboard.metainfo.xml"
if grep -Eq '^(make)?depend = kscreenlocker([<=>]|$)' "$metadata"; then exit 1; fi
library=$stage/lib/libKScreenLocker.so.6
[[ "$library" -ef "$stage/lib/libKScreenLocker.so.$release" ]]
readelf -d "$library" | grep -F 'Library soname: [libKScreenLocker.so.6]'

# Each installed qmldir must point to the type information produced by Qt.
for module in org/flufflinux/fllm/locker/fllmlocker \
              QtQuick/VirtualKeyboard/Styles/Breeze/breezestyle \
              org/kde/plasma/keyboard/lib/keyboardlib \
              org/kde/kscreenlocker/kscreenlocker_greet; do
    dir="$stage/lib/qt6/qml/${module%/*}"
    types="${module##*/}.qmltypes"
    grep -Fqx "typeinfo $types" "$dir/qmldir"
    test -s "$dir/$types"
done

# Compare the public interface when the distribution package is available.
if [[ -f /usr/lib/libKScreenLocker.so.6 ]]; then
    exports() { nm -D --defined-only "$1" | awk '/ScreenLocker/ {print $3}' | sort -u; }
    missing=$(comm -23 <(exports /usr/lib/libKScreenLocker.so.6) <(exports "$library"))
    if [[ -n $missing ]]; then printf 'Missing exports\n%s\n' "$missing" >&2; exit 1; fi
fi

box=(bwrap --die-with-parent --unshare-pid --unshare-net --ro-bind / /
     --dev /dev --proc /proc --tmpfs /tmp --tmpfs /run
     --ro-bind "$PWD" /tmp/fllm-test --chdir /tmp/fllm-test
     --setenv LD_LIBRARY_PATH /tmp/fllm-test/fakeroot/usr/lib)
if [[ -d /run/udev ]]; then box+=(--ro-bind /run/udev /run/udev); fi
for device in /dev/dri/renderD*; do
    if [[ -c $device ]]; then box+=(--dev-bind "$device" "$device"); fi
done
# KWin and KLibexec can use absolute paths to launch both executables.
for path in lib/kscreenlocker_greet lib/kscreenlocker_worker \
        lib/qt6/qml/org/kde/kscreenlocker lib/qt6/plugins/plasma/kcms/systemsettings/kcm_screenlocker.so \
        lib/pam.d/kde lib/pam.d/kde-fingerprint lib/pam.d/kde-smartcard \
        share/plasma/shells/org.flufflinux.fllm; do
    box+=(--ro-bind "$stage/$path" "/usr/$path")
done
"${box[@]}" ldd /usr/bin/kwin_wayland | grep -F 'libKScreenLocker.so.6 => /tmp/fllm-test/fakeroot/usr/lib/'
for binary in lib/kscreenlocker_greet bin/plasma-keyboard; do
    version=$("${box[@]}" env QT_QPA_PLATFORM=offscreen "fakeroot/usr/$binary" --version)
    [[ "$version" == *" $release" ]] || { echo "Unexpected $binary version: $version" >&2; exit 1; }
done
"${box[@]}" bash tests/lockscreen/smoke.sh
"${box[@]}" bash tests/lockscreen/output-cycles.sh "${1:-10}"
