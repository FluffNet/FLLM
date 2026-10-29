#!/bin/bash
# Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
set -eu
cd "$(dirname "$0")/.."
source .INSTALL
fixture=$(mktemp -d)
trap 'rm -rf -- "$fixture"' EXIT
mkdir -p "$fixture/plasmalogin/.config" "$fixture/plasmalogin/wallpapers"
printf 'settings' > "$fixture/plasmalogin/.config/greeter"
printf 'image' > "$fixture/plasmalogin/wallpapers/a b.png"
chmod 600 "$fixture/plasmalogin/.config/greeter"
ln -s 'a b.png' "$fixture/plasmalogin/wallpapers/current"
fllm_migrate_state "$fixture"
cmp "$fixture/plasmalogin/.config/greeter" "$fixture/FLLM/.config/greeter"
[ -L "$fixture/FLLM/wallpapers/current" ]
[ "$(ls -l "$fixture/FLLM/.config/greeter" | cut -c1-10)" = '-rw-------' ]
printf 'new' > "$fixture/FLLM/.config/greeter"
fllm_migrate_state "$fixture"
[ "$(cat "$fixture/FLLM/.config/greeter")" = new ]
[ "$(cat "$fixture/plasmalogin/.config/greeter")" = settings ]
mkdir "$fixture/outside"
rm "$fixture/FLLM/wallpapers/current"
ln -s "$fixture/outside" "$fixture/FLLM/.blocked"
mkdir "$fixture/plasmalogin/.blocked"
printf 'no' > "$fixture/plasmalogin/.blocked/no"
fllm_migrate_state "$fixture"
[ ! -e "$fixture/outside/no" ]
# Mock account tools: no system account is modified by this test.
old='plasmalogin:x:950:950:Greeter:/var/lib/plasmalogin:/usr/bin/nologin'
new=''
oldgroup='plasmalogin:x:950:'
newgroup=''
fail_user=0
calls=''
getent() {
 case "$1:$2" in
 passwd:plasmalogin) [ -n "$old" ] && printf '%s\n' "$old" ;;
 passwd:flufflinuxlogin) [ -n "$new" ] && printf '%s\n' "$new" ;;
 group:plasmalogin) [ -n "$oldgroup" ] && printf '%s\n' "$oldgroup" ;;
 group:flufflinuxlogin) [ -n "$newgroup" ] && printf '%s\n' "$newgroup" ;;
 *) return 1 ;;
 esac
}
usermod() {
 calls="$calls usermod $*"
 [ "$fail_user" = 0 ] || return 1
 [ "$*" = '-l flufflinuxlogin -d /var/lib/FLLM plasmalogin' ]
 new='flufflinuxlogin:x:950:950:Greeter:/var/lib/FLLM:/usr/bin/nologin';old=''
}
groupmod() {
 calls="$calls groupmod $*"
 [ "$*" = '-n flufflinuxlogin plasmalogin' ]
 newgroup='flufflinuxlogin:x:950:';oldgroup=''
}
systemd-sysusers() { calls="$calls sysusers"; }
fail_user=1
if fllm_migrate_account; then exit 1; fi
[ -n "$old" ] && [ -n "$oldgroup" ]
fail_user=0
fllm_migrate_account
[ -z "$old" ] && [ -z "$oldgroup" ]
[ "${new#flufflinuxlogin:x:950:950:}" != "$new" ]
calls=''
fllm_migrate_account
[ "$calls" = ' sysusers' ]
old='plasmalogin:x:951:951:Other:/var/lib/plasmalogin:/usr/bin/nologin'
if fllm_migrate_account; then exit 1; fi
[ "$calls" = ' sysusers' ]
# Interrupted rename: new login exists, group rename still pending.
old='';newgroup='';oldgroup='plasmalogin:x:950:'
fllm_migrate_account
[ -z "$oldgroup" ] && [ -n "$newgroup" ]
printf 'PASS: state, hidden files, wallpapers, symlinks, conflicts, account rename, retries, active-account failure and identity collisions.\n'
