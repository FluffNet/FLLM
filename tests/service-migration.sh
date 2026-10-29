#!/bin/bash
# Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
set -eu
cd "$(dirname "$0")/.."
source .INSTALL
fixture=$(mktemp -d)
trap 'rm -rf -- "$fixture"' EXIT
root="$fixture/root"
mkdir -p "$root/etc/systemd/system/graphical.target.wants"
fail_enable=0
fail_disable=0
disable_calls=0
systemctl() {
    [ "$1" = "--root=$root" ] || return 1
    shift
    case "$*" in
        'enable --force fllm.service')
            [ "$fail_enable" = 0 ] || return 1
            ln -sfn /usr/lib/systemd/system/fllm.service "$root/etc/systemd/system/display-manager.service"
            ;;
        'disable plasmalogin.service')
            disable_calls=$((disable_calls + 1))
            [ "$fail_disable" = 0 ] ;;
        'is-enabled --quiet fllm.service')
            [ "$(readlink "$root/etc/systemd/system/display-manager.service")" = /usr/lib/systemd/system/fllm.service ] ;;
        *) printf 'Unexpected systemctl operation: %s\n' "$*" >&2; return 1 ;;
    esac
}
# Fresh install and repeat upgrades always enable FLLM.
fllm_enable_service "$root"
fllm_enable_service "$root"
# Old enabled service, dangling wants link, and unrelated links.
ln -sfn /usr/lib/systemd/system/plasmalogin.service "$root/etc/systemd/system/display-manager.service"
ln -s /usr/lib/systemd/system/plasmalogin.service "$root/etc/systemd/system/graphical.target.wants/plasmalogin.service"
ln -s /usr/lib/systemd/system/example.service "$root/etc/systemd/system/example.service"
fllm_enable_service "$root"
[ ! -L "$root/etc/systemd/system/graphical.target.wants/plasmalogin.service" ]
[ -L "$root/etc/systemd/system/example.service" ]
[ "$(readlink "$root/etc/systemd/system/display-manager.service")" = /usr/lib/systemd/system/fllm.service ]
[ "$disable_calls" = 0 ]
# Existing legacy units are disabled, and real failures remain failures.
mkdir -p "$root/usr/lib/systemd/system"
: > "$root/usr/lib/systemd/system/plasmalogin.service"
fllm_enable_service "$root"
[ "$disable_calls" = 1 ]
fail_disable=1
if fllm_enable_service "$root"; then exit 1; fi
[ "$disable_calls" = 2 ]
fail_disable=0
# Failed initial enable leaves the old boot selection untouched.
ln -sfn /usr/lib/systemd/system/plasmalogin.service "$root/etc/systemd/system/display-manager.service"
fail_enable=1
if fllm_enable_service "$root"; then exit 1; fi
[ "$(readlink "$root/etc/systemd/system/display-manager.service")" = /usr/lib/systemd/system/plasmalogin.service ]
printf 'PASS: fresh install, repeat upgrade, legacy enablement, dangling links, unrelated links and failed enable.\n'
