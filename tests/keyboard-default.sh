#!/usr/bin/env bash
# Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
set -eu
source "$(dirname "$0")/../.INSTALL"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/bin" "$work/etc" "$work/alice/.config" "$work/system"
printf 'UID_MIN 1000\n' > "$work/etc/login.defs"
printf '[Wayland]\nInputMethod=old.desktop\n[Other]\nKeep=yes\n' > "$work/alice/.config/kwinrc"
cp "$work/alice/.config/kwinrc" "$work/original"
cat > "$work/bin/kwriteconfig6" <<'STUB'
#!/usr/bin/env python3
import configparser,sys
p=sys.argv[sys.argv.index('--file')+1]
c=configparser.ConfigParser(); c.optionxform=str; c.read(p)
g=sys.argv[sys.argv.index('--group')+1]
if not c.has_section(g): c.add_section(g)
c[g][sys.argv[sys.argv.index('--key')+1]]=sys.argv[-1]
with open(p,'w') as f: c.write(f)
STUB
chmod +x "$work/bin/kwriteconfig6"
export PATH="$work/bin:$PATH"
getent() {
    printf 'alice:x:1000:1000::%s/alice:/bin/bash\n' "$work"
    printf 'daemon:x:10:10::%s/system:/bin/bash\n' "$work"
}
runuser() { [ "$1" = -u ] && [ "$2" = alice ] && [ "$3" = -- ]; shift 3; "$@"; }
fllm_set_default_keyboard "$work"
cmp "$work/original" "$work/alice/.config/kwinrc.pre-fllm-keyboard"
grep -q 'Keep = yes' "$work/alice/.config/kwinrc"
grep -q 'org.kde.plasma.keyboard.desktop' "$work/alice/.config/kwinrc"
grep -q 'org.kde.plasma.keyboard.desktop' "$work/etc/xdg/kwinrc"
grep -q 'org.kde.plasma.keyboard.desktop' "$work/etc/skel/.config/kwinrc"
[ ! -e "$work/system/.config" ]
printf '[Wayland]\nInputMethod=user-choice.desktop\n' > "$work/alice/.config/kwinrc"
fllm_set_default_keyboard "$work"
grep -q user-choice.desktop "$work/alice/.config/kwinrc"
# An already-migrated installation must receive skel without resetting users.
rm "$work/var/lib/FLLM/default-keyboard-skel-v1"
printf '[Other]\nKeep=yes\n' > "$work/etc/skel/.config/kwinrc"
fllm_set_default_keyboard "$work"
grep -q user-choice.desktop "$work/alice/.config/kwinrc"
grep -q 'Keep = yes' "$work/etc/skel/.config/kwinrc"
grep -q 'org.kde.plasma.keyboard.desktop' "$work/etc/skel/.config/kwinrc"
printf 'PASS: existing account migration, backup, unrelated settings, new-account default and later choices.\n'
