# Keyboard resource lifetime validation

The input-method client now explicitly destroys its deactivated Wayland context
and keyboard proxy. The generated QtWayland destructors do not do this. Keyboard
release requests are version-guarded; version 1 uses local proxy destruction.
The process-global input method clears its active context at application quit,
while the Wayland connection still exists, rather than at static teardown.

The greeter stores guarded pointers to window-owned shortcuts. Destroying a
window therefore cannot leave pointers that a later layout reconfiguration
attempts to delete again. Shortcut selection and activation behavior are unchanged.

## Evidence

Isolated dev-vm tests used Qt 6.12.0 and the real keyboard executable with the
repository's mock Wayland compositor. No installed service was replaced.

- The original client fails the new resource test on its first deactivation:
  one server context remains. The corrected client releases all 30 contexts.
- All 14 keyboard suite entries pass, covering on-screen character input,
  keyboard navigation, plain hold, alternate-character long press, short presses,
  diacritic navigation, compose/dead keys, space repeat, key forwarding and
  clean normal process exit.
- The first cleanup implementation exposed a shutdown-order crash. Clearing the
  process-global context before application teardown fixes that regression;
  the suite now explicitly requires normal exit with code zero.
- The original shortcut code crashes after window destruction followed by
  shortcut reconfiguration. Guarded pointers pass 30 repetitions plus replacement
  while the window remains alive (four QtTest entries including setup/cleanup).
- The production greeter and keyboard targets build successfully.

The fixture exercises the normal version-1 input-method keyboard path. It does
not establish physical touch/keyboard feel, every compositor-loss ordering, or
hardware graphics behavior. These fixes do not identify the owner of the
separate reported 13 GiB global shared-memory buildup.

Run the compositor fixture with `QT_QPA_PLATFORM=wayland` and pass
`-platform offscreen` to `mockinputmethodcompositor` itself. The former selects
Wayland for its child keyboard; the latter keeps only the fixture offscreen.
Run `shortcutlifetimetest` from `tests/keyboard` on a private session bus with
`QT_QPA_PLATFORM=offscreen`.
