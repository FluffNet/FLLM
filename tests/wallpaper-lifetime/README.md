# Wallpaper object lifetime regression

Build with `BUILD_TESTING=ON`, then build `wallpaper-lifetime-test` and run
`ctest -R '^wallpaper-lifetime$' --output-on-failure`.

The test needs the normal installed Plasma wallpaper plugin plus `xvfb-run` and
`dbus-run-session`. CMake registers it only when those two runners are available.
It uses an isolated X display, private session bus, temporary configuration and
the Qt software backend. It does not start a login session or invoke PAM.

Thirty synthetic output removal/addition cycles exercise the real wallpaper
window/plugin glue. Every removed window, plugin root, configuration loader and
property map must be destroyed. The plugin's visual parent alone is insufficient
because QObject ownership is separate.

This checks object lifetime, not hardware rendering, real output removal, RDP,
physical input or an overnight memory plateau. Those need separate measurements.

### Window migrated before removal

With two platform screens available, set `FLLM_TEST_MIGRATED_SCREEN=1` to move
the original window to the other screen before emitting the original screen's
removal signal. This exercises the removal callback's identity rule; it is a
forced ordering regression, not evidence that a particular compositor emits
that ordering. It fails on the first retained window, avoiding continued growth.
`FLLM_TEST_CYCLES=1000` requests the bounded extended run (default 30, maximum
1000). The timeout scales with the selected cycle count. Both modes use the real
wallpaper/plugin ownership path; they do not test hardware output signaling.

Set `FLLM_TEST_KEEP_SECOND_SCREEN=1` together with migration mode to retain the
other output's real wallpaper view. The test requires that view and its plugin
configuration to survive every removal of the first output. This guards against
fixing retention by indiscriminately deleting unrelated displays.
