# flufflinux-kscreenlocker

This is FLLM's in-tree Plasma 6 locker. Build it with `make fakeroot` at the
root of FLLM. The resulting package owns the locker library, greeter, PAM
worker, settings module, KDE configuration, translations and D-Bus interfaces.
The FLLM unlock interface lives in `src/frontend/lockscreen` at the project root.

## Source and compatibility

- The base is [KScreenLocker 6.8.4](https://download.kde.org/stable/plasma/6.8.4/kscreenlocker-6.8.4.tar.xz).
  The archive SHA-256 is `e8fac565c4d97a2805ebb89991f8fc67329bad74f4999cb3c722fe5848875393`.
- The Wayland socket backports belong together. [a607f91](https://github.com/KDE/kscreenlocker/commit/a607f912afccc22cdd5b0cb2f35c9371ca84a72f)
  passes the descriptor to the greeter without duplicating it in KWin.
  [e70cab8](https://github.com/KDE/kscreenlocker/commit/e70cab882be5f0e451d9fa8f80fa6e7bdd166d5d)
  makes `KSldApp` close the descriptor on replacement, unlock or destruction.
- The profiles under `pam/` match the [Arch Linux 6.8.4-1 recipe](https://gitlab.archlinux.org/archlinux/packaging/packages/kscreenlocker/-/blob/6.8.4-1/PKGBUILD).
  Keep the service names and the administrator override path under `/etc/pam.d`.
- The files under `shell/` come from Plasma Desktop 6.8.4's
  `org.kde.plasma.desktop/contents/lockscreen`. They ship in the FLLM shell
  so the locker can load them without looking up another shell's files.
  The configuration UI uses FLLM's defaults and the Plasma Desktop catalog.
- The greeter selects the basic Qt Quick render loop locally while constructing
  its views. Keep this override out of the desktop KWin service.
- The build isolates the settings target and installation paths from the
  login manager. The default shell is `org.flufflinux.fllm`. The existing
  shell override and emergency fallback remain available.

Keep the public CMake target `PW::KScreenLocker`, Qt module
`org.kde.kscreenlocker`, D-Bus names and executable paths compatible with
Plasma. The library filename, greeter and Pacman entries follow FLLM's
`pkgver`. Keep the SONAME and CMake API compatibility level independent
of the FLLM release. Review upstream security fixes independently and rerun
`tests/lockscreen/bundled.sh` after updates to KWin or the locker.
