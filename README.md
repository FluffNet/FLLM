## Fluff Linux Login Manager

Fluff Linux Login Manager provides a display manager for KDE Plasma, based on [KDE’s login manager](https://invent.kde.org/plasma/plasma-login-manager), originally forked from [SDDM](https://github.com/sddm/sddm), with a frontend providing a greeter, wallpaper plugin integration and System Settings module (KCM).

## Locking a Plasma Wayland session

FLLM builds its own screen locker from `vendor/flufflinux-kscreenlocker`.
Pacman replaces the standalone `kscreenlocker` package when FLLM is installed.
The bundled library keeps the `libKScreenLocker.so.6` interface used by KWin.
The locker and keyboard ship as modules of the same FLLM package. Both
modules and their `kscreenlocker` and `plasma-keyboard` aliases use the full
FLLM release from `pkgver`. Pacman compares this release numerically against
version requirements. For example, `2027.1-3` satisfies `kscreenlocker>=6.9`.
Check compatibility with KWin separately when upgrading Plasma.
The locker keeps a separate Plasma API level for CMake clients.
FLLM still uses Plasma, Qt, KDE Frameworks and system PAM. A new ABI or a
higher minimum required by KWin may require updating the fork.

The locker defaults to the FLLM shell even outside a systemd-managed session.
The package adds a default shell to the KWin user service. It takes effect
when the next session starts. An explicit `[Shell] ShellPackage` selection in
`plasmashellrc` takes precedence. The desktop shell and its layout are unchanged.

The lock screen shares the login clock, profile, password controls and keyboard
indicator. The session label below the account name shows **Signed in** or
**Connected remotely**, using the same user-owned FNRDP marker as the login
screen. SSH connections do not change this label.
The clock and date appear over the wallpaper on every display with enough room
when the lock screen clock is enabled. Unlock controls stay on Plasma's primary
display. If it disappears, the controls move to the next connected display in
Plasma's output order. Input on either display restarts a fixed 30-second
timer. When it expires, the locker clears the password and hides the controls.
Pointer activity that wakes the controls centers the pointer on the primary
display when supported by the compositor. Typing leaves the pointer in place.

The lock screen uses the session's lock wallpaper, clock visibility, media settings
and keyboard layouts. KWin and the bundled screen locker enforce the lock and run
the session owner's PAM authenticators. Unlocking resumes the same session.
The login and lock screens stack the available actions in the bottom corner.
**Hibernate** is available only on the lock screen. **Switch User** appears
for multiple eligible users or directory logins (LDAP, Winbind or SSSD in
the NSS passwd sources). On the lock screen Plasma must also allow switching.
The login screen opens the username form, with **List Users** to return to
the account list. If the form is already the only view, switching clears it.

**Restart** and **Shut Down** temporarily replace the actions with a confirmation.
**Cancel** is highlighted first. Enter cancels, while Tab followed by Enter
confirms the selected action. The locker always warns about unsaved work. The
login screen warns when a desktop is in use. Only an active FNRDP connection
adds the remote warning. SSH alone does not trigger it. Both screens recheck
before accepting and refocus Cancel if the warning changes. A successful
fingerprint match dismisses a pending confirmation. The normal system power
permissions still apply.

Shared password
and fingerprint prompts use the login catalogs. The primary action says Unlock.
The locker supplies PAM prompts and account restriction details.
On an active logind session, the locker starts authentication without waiting
for input and keeps it ready when the password controls fade. Fingerprint
matching still uses the system locker PAM service. Switching away or suspending
pauses authentication. FNRDP keeps the physical seat on the greeter, so an
inactive desktop with an active FNRDP connection can request a password prompt
while its unlock controls are visible. Disconnecting clears the inactive
desktop's input and stops the prompt. PAM still verifies every unlock.
Without session information, interact with the screen to start authentication.

The lock screen runs inside the user's existing Wayland compositor. It starts
no additional KWin instance and changes no desktop effect settings.
`kscreenlocker_greet` selects the basic Qt Quick render loop when constructing
its views to avoid retaining render resources as outputs disappear and return.
It restores the previous environment immediately after construction. KWin and
desktop applications keep their own render loop selection.

After staging, run `tests/lockscreen/bundled.sh 10` on Plasma 6 to compare the
locker interface, test the staged greeter and worker, and run KWin on two
virtual displays. This test uses Bubblewrap and binutils without root access.
It hides the host's session sockets and leaves the installed packages alone.

Run `tests/lockscreen/smoke.sh` for a quick check of both
layout directions with the real locker in offscreen test mode. The test uses
synthetic input, never submits a password and does not lock the desktop.

Run `tests/lockscreen/output-cycles.sh 160` in a Plasma test VM to exercise a
private KWin session with two virtual displays and software OpenGL. The test
samples active effects with animations enabled, checks the lock and the number
of views created, and prints process RSS in KiB. Compare the settled value
with the samples after warmup. For the shared language inventory run
`python3 tests/translations/check.py --inventory /path/to/languages.md`.

## Systemd

Systemd is a hard requirement for future plans, see 
https://invent.kde.org/plasma/plasma-login-manager/-/issues/48

### What we want

 - Great out-of-box experience in multi-monitor and high DPI and HDR
 - Keyboard layout switching
 - Virtual keyboards
 - Easy Chinese/Japanese/Korean/Vietnamese (CJK) input
 - Screen readers for blind people (which then means volume control)
 - Remote (VNC/RDP) support from startup
 - Deeper Plasma integration including:
    - Display and keyboard brightness control
    - Full power management
    - Pairing trusted bluetooth devices
    - Login to known Wi-Fi for remote LDAP

### Build and stage for Fluff Linux packaging

Version: **2027.1-3** (`2027.1` application version, package release `3`).

On the default Fluff Linux PAM stack, a user with fingerprints enrolled in KDE
System Settings can scan at the local greeter while the password field is
available. Fingerprint login can open the desktop, and a password-protected
KWallet may prompt for its password afterward. A customized password
authentication stack that FLLM does not recognize uses the existing password
login path.

During a cold FNRDP login the new desktop's locker can still hold the
reader when the console returns to the greeter. If PAM reports the reader
unavailable before the scan prompt, the greeter briefly retries discovery
on the active seat. Each attempt rechecks enrollment and starts a fresh PAM
transaction. This recovery is separate from normal scan retries.

On Fluff Linux or Arch Linux, run as your normal user:

```sh
make fakeroot
```

This configures a Release build in `build/`, compiles FLLM, and prepares a fresh
`fakeroot/` containing the installed filesystem and hidden `.PKGINFO` metadata and `.INSTALL` migration hook.
Pass the contents of that directory to the Fluff Linux packaging tools.
No sudo or separate fakeroot utility is needed. The command does not install
onto the host, enable services, or create a package archive.

The root `.PKGINFO` is the single source of truth for the release version.
CMake reads its application version and package release from that file.
Staging calculates
`size` and `builddate`; `SOURCE_DATE_EPOCH` can supply a reproducible timestamp.
Successful staging replaces previous output. Failed compilation or installation
preserves the previous `fakeroot/`. Keep personal files outside that directory.

```sh
make fakeroot BUILD_DIR=build-package JOBS=4
```

The default is two build jobs. `make build` compiles without staging. Keep the
build directory separate from the source root and outside `fakeroot/`.

Build requirements include CMake 3.24+, a C++23 compiler, gettext, pkgconf,
extra-cmake-modules 6.30+, KConfig 6.33+, Qt 6.11+ (including tools and shader tools), and the
KDE/PAM/systemd development dependencies specified in `CMakeLists.txt`.
The bundled Plasma Keyboard also needs Qt Virtual Keyboard, Qt Wayland private
headers, and wayland-protocols.
Runtime packages are listed in `.PKGINFO`. This imported development snapshot
requires these versions; changing the FLLM version does not lower them.

The package installs `/usr/bin/fllm` and `fllm.service`, and uses Arch PAM configuration. It provides and replaces
`plasma-login-manager`, and conflicts with it because their installed paths overlap.

### Configuration

Selecting an account applies its saved KDE display scales to the greeter's
KWin session. FLLM matches enabled connectors in `kwinoutputconfig.json` and
keeps adjacent monitors together. Missing or unusable scales fall back to
the greeter's initial scale for that monitor. The greeter keeps its own
display modes and leaves the user's desktop settings unchanged.

Login Screen > Appearance includes idle delays. Controls hide after 30 seconds by default; displays turn off 60 seconds after the controls hide (90 seconds total). Set the display-off delay to 0 to keep displays on. The corresponding `[Greeter]` keys are `ControlsTimeout` and `ScreenOffTimeout`, in seconds. Existing explicit settings are preserved. Pointer movement after idle restores the controls and returns the cursor to the login display; while active, the cursor can move freely across displays.

The Fluff Linux Login Manager frontend is configured by users through `/etc/FLLM.conf`, which overrides distro-provided defaults at `/usr/lib/FLLM/defaults.conf`. In managed scenarios, the latter file can be modified to set a default wallpaper or login session, with the settings module disabled via Kiosk.

Local configuration snippets are read from `/etc/FLLM/` by both the daemon
and frontend. The settings module writes `/etc/FLLM.conf`. On package installation and upgrade, `.INSTALL` copies legacy
`/etc/plasmalogin.conf` to `/etc/FLLM.conf` and snippets from
`/etc/plasmalogin.conf.d/` or `/etc/plasmalogin.d/` into `/etc/FLLM/`.
Existing FLLM files win; conflicting legacy files are reported for manual review.
Original files and their permissions are preserved. `.pacsave` files are used
when their original is absent; `.pacnew` and `.pacorig` snippets are ignored.
Symlinks are skipped with a message. Repeating migration leaves existing FLLM
settings intact. Include both hidden metadata files when assembling the package.

### Greeter account and persistent state

The greeter runs as `flufflinuxlogin` (group `flufflinuxlogin`), with home and
persistent state in `/var/lib/FLLM`. Runtime files use `/run/FLLM`.
The install hook copies `/var/lib/plasmalogin` recursively, including hidden
settings and wallpapers, retaining the original tree as a recovery copy.
Existing destination entries win; conflicts are reported and remain in the old
tree. Archive copying preserves permissions, ownership, symlinks and, on Linux,
extended attributes. Migrated configuration files also update absolute wallpaper references from
`/var/lib/plasmalogin/` to `/var/lib/FLLM/`; the originals remain unchanged.

The hook renames the existing account and group using `usermod` and `groupmod`,
keeping their numeric IDs and existing file ownership. It updates the account
home before creating directories with systemd-tmpfiles. Fresh installs create
the new account through systemd-sysusers. Conflicting accounts/groups and custom
home directories require manual resolution. If the greeter is running and the
rename fails, retry the upgrade from a maintenance session with the display
manager stopped. The hook never kills sessions or restarts the display manager.
It does not migrate live runtime sockets or authentication files.

### Service activation

Package installation and upgrade enable `fllm.service` and point the
`display-manager.service` alias at it, even if no login manager was previously
enabled. The hook disables `plasmalogin.service` and removes stale links to that
old unit. It uses offline systemctl operations, so image/chroot installations
are supported. It does not start, stop or restart the running display manager;
the new service is selected for the next boot. Account/state migration must
succeed before service activation proceeds.

### Bundled virtual keyboard

`vendor/flufflinux-plasma-keyboard` contains the FluffNet fork of KDE Plasma
Keyboard 6.8.1. It builds and stages together with FLLM through `make fakeroot`.
The package provides `plasma-keyboard` and conflicts with the standalone
package, retaining its executable and desktop integration paths.

Only FLLM's KWin session enables `FLLM_GREETER_KEYBOARD=1` and accepts the
selected user's validated XKB profile over D-Bus. During a Plasma screen lock,
the bundled keyboard switches to the same tablet layout using the session's
active KWin layout and matching XKB variants. Unlocking restores the desktop
keyboard. FLLM suppresses the lock screen's duplicate layout popup while
keeping the field indicator, layout switcher and other Plasma notifications.
The tablet layout includes a wide spacebar, ABC/symbol controls, the installed Plasma emoji
catalog (with a bundled fallback palette) and a language picker beside the spacebar. Downward flicks enter the
small printed symbols; holding a key opens available alternatives. Normal desktop
sessions retain Plasma Keyboard's existing locale settings and language picker.
No virtual-keyboard selection writes the user's preferences.

The emoji picker has horizontally swipeable categories and a bottom control row.
Login and lock screens never create emoji history or show a recent/popular group. Regular
desktop sessions keep a local list of the 48 most recently selected emoji.

Hold an emoji with the small variant marker to choose a skin tone. The chooser
uses existing sequences from the installed Plasma catalog, including supported
joined and mixed-tone emoji. Holding or dismissing it inserts nothing; selecting
a variant inserts only that variant. FLLM saves no tone preference or history.

For emoji and letter alternatives, hold, slide over a choice, and release to
insert it. The chooser owns that held gesture so it cannot scroll the emoji
page; releasing outside after sliding cancels. A globe tap cycles layouts and a
hold opens the compact layout list. The globe follows the current theme, and
the emoji return key follows the active alphabet (for example, אבג in Hebrew).

Vendor configuration snippets use `/usr/lib/FLLM/FLLM.conf.d/`. The package installs
`/usr/lib/sysusers.d/FLLM.conf` and `/usr/lib/tmpfiles.d/FLLM.conf`. Install and
upgrade hooks copy legacy vendor defaults and snippets before package replacement,
without overwriting existing FLLM configuration.

### Translations

`translations/languages.tsv` records the shared Fluff language inventory and
its KDE catalog names; `translations/regions.tsv` maps all 172 regional choices. The greeter, login settings, virtual keyboard and keyboard
settings each have a PO catalog for every supported language/script choice,
with separate Brazilian Portuguese and Swiss German catalogs. Regional aliases use the same
translated text; Chinese and Punjabi script choices and Serbian Latin remain
separate. Catalogs are compiled and included by `make fakeroot`.

Run `make check-translations` after changing user-visible strings. It extracts
current messages and checks all supported catalogs for missing/fuzzy entries,
valid gettext syntax, matching contexts, placeholders and markup. It needs
Python 3 and gettext, with no additional Python packages. Edit translations in
`po/` and `vendor/flufflinux-plasma-keyboard/po/`.

To check actual KDE catalog loading from a staged package, build the small test
in `tests/translations` and run
`python3 tests/translations/check-runtime.py fakeroot build-translation-tests/translation-runtime`.
This exercises language, script and country aliases against the compiled catalogs.

The bundled virtual keyboard is named Fluff Linux Keyboard in the interface. On
first installation of this migration, `.INSTALL` selects it for existing login
accounts and sets the KDE system default for new accounts. Existing user KWin
configuration is backed up as `kwinrc.pre-fllm-keyboard`. Subsequent upgrades
preserve user choices. Existing desktop sessions pick up the default at their
next login. Internal desktop IDs and executable names remain compatible.

### Licensing and corresponding source

See `LEGAL-NOTICES.txt`, the per-file notices and license
texts. `make fakeroot` now includes the complete corresponding source archive
inside the package at `/usr/share/doc/flufflinux-login-manager/source/` and
writes the same archive plus a SHA-256 checksum to `release-sources/`.
Retain the in-package source copy. Publishing a separate download is optional.
The pre-build source manifest is checked again when staging; if inputs changed
during compilation, staging fails rather than associating different source
with the binaries. Extracted source builds with the same `make fakeroot` command.

### Login lockout countdown

Selecting a user checks the `pam_faillock` policy used by the `plasmalogin` PAM
service and shows a countdown before another login attempt is needed. The
privileged daemon reads the policy and tally without authenticating, resetting
failures or changing system settings. Module arguments override `faillock.conf`;
`unlock_time = 180`, for example, uses three minutes. Administrator-only locks
show a message instead of a timer. The display ticks every second and refreshes
its snapshot every five seconds, including policy changes and administrator
resets. Old replies are discarded when the selected user changes.

This is advisory; PAM still decides whether login is allowed. Other lockout
modules, ambiguous PAM stacks, unavailable records and malformed records do not
produce an estimated timer. The reader supports Linux-PAM's native faillock tally
format and the normal PAM `auth include`/`substack` chain used by Fluff Linux.

The tests under `tests/keyboard` cover countdowns, expiry, policy changes,
malformed records and stale replies. Run `sudo build-keyboard-tests/pamlockouttest`
from a regular account to compare the reader with real PAM using private
temporary configuration and tally files. It does not change the system PAM
configuration or the account's actual lockout records.
