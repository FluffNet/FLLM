# Queued greeter teardown regression

Build `greeter-lifetime-probe` and `plasma-login-greeter` with `BUILD_TESTING=ON`.
On an isolated display/private session bus, run the greeter with `--test` and
`LD_PRELOAD` pointing to the built probe module. Use temporary
XDG configuration/data/cache directories and a bounded runner. Never inject this
probe into a working login screen.

The test queues login-display activation in the real Main.qml, then destroys
those actual views in the same event-loop turn. It exits 1 if delayed QML work
reports an exception, 2 if no view was exercised, or 0 after successful teardown.
An outer timeout is required for startup failures. The module refuses to act
unless the process is named plasma-login-greeter and has --test selected.

This is a forced callback-ordering test, with no PAM or login. It reproduces the
reported Main.qml:32 null-window exception on the old implementation. Passing
it does not establish graphics-buffer release or explain the shared-memory OOM.
