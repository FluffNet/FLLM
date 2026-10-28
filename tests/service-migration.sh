#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
source .INSTALL
fixture=$(mktemp -d)
trap 'rm -rf -- "$fixture"' EXIT
root="$fixture/root"
mkdir -p "$root/etc/systemd/system/graphical.target.wants"
fail_enable=0
systemctl() {
    [ "$1" = "--root=$root" ] || return 1
    shift
    case "$*" in
        'enable --force fllm.service')
            [ "$fail_enable" = 0 ] || return 1
            ln -sfn /usr/lib/systemd/system/fllm.service "$root/etc/systemd/system/display-manager.service"
            ;;
        'disable plasmalogin.service') return 1 ;; # removed unit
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
# Failed initial enable leaves the old boot selection untouched.
ln -sfn /usr/lib/systemd/system/plasmalogin.service "$root/etc/systemd/system/display-manager.service"
fail_enable=1
if fllm_enable_service "$root"; then exit 1; fi
[ "$(readlink "$root/etc/systemd/system/display-manager.service")" = /usr/lib/systemd/system/plasmalogin.service ]
printf 'PASS: fresh install, repeat upgrade, legacy enablement, dangling links, unrelated links and failed enable.\n'
