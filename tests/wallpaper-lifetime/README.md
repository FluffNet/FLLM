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
