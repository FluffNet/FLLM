# Queued greeter teardown regression

Build `greeter-lifetime-probe` and `plasma-login-greeter` with `BUILD_TESTING=ON`.
On an isolated two-output display/private session bus, run the greeter with `--test` and
`LD_PRELOAD` pointing to the built probe module. Use temporary
XDG configuration/data/cache directories and a bounded runner. Never inject this
probe into a working login screen.

The test checks normal queued login-display activation, changes the selected
output while activation is queued, and verifies that the new selection stays
active. It then queues activation in the real Main.qml and destroys those actual
views in the same event-loop turn. It exits 1 for a delayed QML exception, 2 for
fewer than two views, 3 for failed live activation, 4 for failed selection transfer,
5 for an unexpectedly missing view, 6 if the existing Close button has no visual children to observe, 7 if any button visual survives the view, or 0 after successful teardown.
An outer timeout is required for startup failures. The module refuses to act
unless the process is named plasma-login-greeter and has --test selected.

This is a forced callback-ordering test, with no PAM or login. It reproduces the
reported Main.qml:32 null-window exception on the old implementation. Passing
it does not establish graphics-buffer release or explain the shared-memory OOM.

Set `FLLM_TEST_GREETER_LIVE_EXIT=1` to leave both views alive at normal application
exit after the activation/selection checks. The outer runner must require a
normal exit with status zero, so a shutdown crash cannot count as success.
