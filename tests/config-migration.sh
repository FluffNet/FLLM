#!/bin/bash
# Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
set -eu
cd "$(dirname "$0")/.."
source .INSTALL
fixture=$(mktemp -d)
trap 'rm -rf -- "$fixture"' EXIT
etc="$fixture/etc"
mkdir -p "$etc/plasmalogin.conf.d" "$etc/plasmalogin.d"
printf '[General]\nNumlock=on\n' > "$etc/plasmalogin.conf"
chmod 600 "$etc/plasmalogin.conf"
printf 'one' > "$etc/plasmalogin.conf.d/10 first.conf"
printf 'two' > "$etc/plasmalogin.d/20.conf"
printf 'backup' > "$etc/plasmalogin.d/30.conf.pacsave"
printf 'ignore' > "$etc/plasmalogin.d/40.conf.pacnew"
ln -s "$etc/plasmalogin.conf" "$etc/plasmalogin.d/link.conf"
fllm_migrate_configs "$etc"
cmp "$etc/plasmalogin.conf" "$etc/FLLM.conf"
[ "$(ls -l "$etc/FLLM.conf" | cut -c1-10)" = '-rw-------' ]
[ "$(cat "$etc/FLLM/10 first.conf")" = one ]
[ "$(cat "$etc/FLLM/20.conf")" = two ]
[ "$(cat "$etc/FLLM/30.conf")" = backup ]
[ ! -e "$etc/FLLM/40.conf.pacnew" ]
[ ! -e "$etc/FLLM/link.conf" ]
printf 'new settings' > "$etc/FLLM.conf"
printf 'new snippet' > "$etc/FLLM/20.conf"
fllm_migrate_configs "$etc"
[ "$(cat "$etc/FLLM.conf")" = 'new settings' ]
[ "$(cat "$etc/FLLM/20.conf")" = 'new snippet' ]
[ -f "$etc/plasmalogin.conf" ]
mkdir "$fixture/saved"
printf 'saved' > "$fixture/saved/plasmalogin.conf.pacsave"
fllm_migrate_configs "$fixture/saved"
[ "$(cat "$fixture/saved/FLLM.conf")" = saved ]
mkdir "$fixture/empty"
fllm_migrate_configs "$fixture/empty"
[ ! -e "$fixture/empty/FLLM.conf" ]
mkdir "$fixture/blocked" "$fixture/blocked/plasmalogin.d" "$fixture/outside"
printf 'keep' > "$fixture/blocked/plasmalogin.d/a.conf"
ln -s "$fixture/outside" "$fixture/blocked/FLLM"
if fllm_migrate_configs "$fixture/blocked"; then exit 1; fi
[ ! -e "$fixture/outside/a.conf" ]
printf 'PASS: migration, permissions, spaces, conflicts, repeat runs, backups, missing configs and symlinks.\n'

lib="$fixture/usr/lib"
mkdir -p "$lib/plasmalogin/plasmalogin.conf.d"
printf '[Greeter]\nShowClock=false\n' > "$lib/plasmalogin/defaults.conf"
printf '[Greeter]\nClockFormat=12h\n' > "$lib/plasmalogin/plasmalogin.conf.d/10-clock.conf"
fllm_migrate_vendor_configs "$lib"
cmp "$lib/plasmalogin/defaults.conf" "$lib/FLLM/defaults.conf"
cmp "$lib/plasmalogin/plasmalogin.conf.d/10-clock.conf" "$lib/FLLM/FLLM.conf.d/10-clock.conf"
printf 'keep new' > "$lib/FLLM/defaults.conf"
fllm_migrate_vendor_configs "$lib"
[ "$(cat "$lib/FLLM/defaults.conf")" = 'keep new' ]

printf 'saved vendor setting' > "$lib/plasmalogin/plasmalogin.conf.d/20.conf.pacsave"
printf 'unmerged package default' > "$lib/plasmalogin/plasmalogin.conf.d/30.conf.pacnew"
printf 'hidden setting' > "$lib/plasmalogin/plasmalogin.conf.d/.hidden"
fllm_migrate_vendor_configs "$lib"
[ "$(cat "$lib/FLLM/FLLM.conf.d/20.conf")" = 'saved vendor setting' ]
[ ! -e "$lib/FLLM/FLLM.conf.d/30.conf.pacnew" ]
[ "$(cat "$lib/FLLM/FLLM.conf.d/.hidden")" = 'hidden setting' ]
printf 'PASS: vendor defaults, snippets, conflicts, hidden files and pacsave recovery.\n'
