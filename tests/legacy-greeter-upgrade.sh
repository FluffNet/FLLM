#!/bin/bash
# Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
set -eu
cd "$(dirname "$0")/.."
source .INSTALL
fixture=$(mktemp -d)
trap 'rm -rf -- "$fixture"' EXIT
marker="$fixture/restart"
legacy=1; active=1; greeter=1; fail_stop=0; fail_start=0; calls=''
getent() { [ "$legacy" = 1 ] || return 2; printf 'plasmalogin:x:950:950:Greeter:/var/lib/plasmalogin:/usr/bin/nologin\n'; }
systemctl() {
    calls="$calls|$*"
    case "$*" in
        'is-active --quiet plasmalogin.service') [ "$active" = 1 ] ;;
        'is-active --quiet fllm.service') return 3 ;;
        'is-active --quiet user@950.service') [ "$greeter" = 1 ] ;;
        'mask --runtime plasmalogin.service'|'unmask --runtime plasmalogin.service') ;;
        'kill --kill-whom=main --signal=SIGKILL plasmalogin.service') ;;
        'stop plasmalogin.service') [ "$fail_stop" = 0 ] || return 1; active=0 ;;
        'stop user@950.service') greeter=0 ;;
        daemon-reload) ;;
        'start fllm.service') [ "$fail_start" = 0 ] ;;
        *) echo "Unexpected service command: $*" >&2; return 1 ;;
    esac
}
loginctl() { [ "$*" = 'terminate-user 950' ] || return 1; calls="$calls|$*"; }
# Fresh installs have no legacy greeter to stop.
legacy=0; fllm_prepare_legacy_greeter "$marker"; [ -z "$calls" ]; [ ! -e "$marker" ]
legacy=1; fllm_prepare_legacy_greeter "$marker"
[ -f "$marker" ]; [ "$active" = 0 ]; [ "$greeter" = 0 ]
[[ "$calls" == *'terminate-user 950'* ]]
[[ "$calls" == *'mask --runtime plasmalogin.service|kill --kill-whom=main --signal=SIGKILL plasmalogin.service|stop plasmalogin.service|unmask --runtime plasmalogin.service'* ]]
fail_start=1
if fllm_start_after_migration "$marker"; then exit 1; fi
[ -f "$marker" ]
fail_start=0; fllm_start_after_migration "$marker"; [ ! -e "$marker" ]
calls=''; fllm_start_after_migration "$marker"; [ -z "$calls" ]
active=1; fail_stop=1
if fllm_prepare_legacy_greeter "$marker"; then exit 1; fi
[ -f "$marker" ]; [ "$active" = 1 ]
[[ "$calls" == *'unmask --runtime plasmalogin.service' ]]
printf 'PASS: live legacy preparation, fresh install, service-account targeting, stop/start failures and retries.\n'
