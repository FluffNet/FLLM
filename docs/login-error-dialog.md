# Login failure reporting

The greeter now presents a modal Breeze dialog with KDE's `dialog-error` icon,
selectable plain text and Close. There is no Copy Details button. Only the
selected login display opens it. Reading an error inhibits idle hiding/screen-off.

## Evidence and meanings

FLLM helper status 1 explains authentication/account rejection, 2 session setup
or unsuccessful session exit, 3 internal/system helper failure, and 4 virtual
terminal setup failure. Unknown codes get an explicit unknown-code explanation,
not an invented cause. Desktop process exits are a separate namespace: code 1
from an arbitrary desktop command does not mean FLLM authentication failure.
Signal failures include the original number and the system's signal description.
Raw PAM/helper, process-launch, socket and logind error text is retained alongside
the explanation. Invalid session configuration is reported before starting PAM.

A helper retains bounded output from the original session child's stdout/stderr
pipes; it does not reopen a user-owned log pathname as root. This replaces the
old redirect to the per-user session log and discarded stdout for user sessions.
Greeter session output remains forwarded. User-session failure output travels
through the existing helper error channel. Programs that log directly to the
journal rather than these streams may still provide no captured output. In that
case the code and an explicit missing-output explanation remain visible.

The Rust report buffer retains at most 8 KiB per seat/process key, strips terminal
and bidi controls and redacts the known submitted password in daemon reports.
It does not ingest PAM conversation responses or the whole system journal.
Applications can emit arbitrary sensitive diagnostic text; this is not a general
secret detector. Error details are visible at the greeter, so they must remain
limited to the failed launch rather than an unrestricted journal viewer.

Reports survive Display/greeter replacement in the same daemon. Exact-content
acknowledgement cannot clear a newer report. A new explicit login clears the
previous report. Successful exits do not produce a failure; successful cleanup
cannot erase an earlier error. Pending errors suppress automatic relogin.
A daemon/process crash loses in-memory reports. No dialog can be guaranteed if
the greeter or display itself cannot run; the journal remains the fallback.
This does not fix the independent FNRDP session-reuse/handoff issue.

## Validation

- Rust report tests: helper meanings, separate desktop exit namespace, exit 64,
  real subprocess stderr/exit, success, bounded UTF-8, redaction, retained
  delivery, seat isolation and stale/exact acknowledgements.
- Build daemon, original helper and greeter with CMake, then run
  `ctest -R login-failure-report --output-on-failure`.
- In an isolated virtual KWin/private D-Bus session run the greeter with `--test`
  and `FLLM_TEST_FAILURE` set to synthetic details. The test verifies visible
  details (ignoring presentation-only direction isolates) and dismissal, then exits. Optional `FLLM_TEST_FAILURE_IMAGE`
  saves the rendered test window. These variables only affect mock test mode.
- No actual password login, destructive session failure or working-service
  replacement is part of this validation. Deploy matching daemon/helper/greeter
  binaries together; the private socket message set was extended.

## Greeter restart ordering

The FLLM greeter launcher now uses a Rust lifecycle adapter to wait for completed
systemd stop jobs for the greeter target, compositor and UI before starting the
replacement target. A rejected start exits with failure instead of entering an
idle event loop without a greeter. Shutdown has a four-second wait bound; startup
has one thirty-second bound across stop/start. Timeout does not claim job completion.
Only FLLM greeter units are addressed; user desktop units are untouched.

Validation: 12 Rust tests passed on macOS and Linux; the Linux launcher built.
A disposable user service with a two-second ExecStop confirmed that a second stop
waited for the already queued stop and returned with the service inactive/dead.
Actual FNRDP handoff reproduction remains a user acceptance test.

## Bounded local reuse of FNRDP desktops

FLLM can resume a single matching desktop started by `fnrdp-host-session`,
`plasmalogin`, `plasmalogin-autologin` or `plasmalogin-fingerprint`.
The service identifies how the desktop started. Returning to it still
requires authentication. FLLM checks account UID,
seat, graphical session type, local status, live state and nonzero VT, leader
and birth timestamp. Ambiguous or unsuitable desktops are refused rather than
starting a duplicate. The original identity and logind owner are rechecked after
authentication. No session is renamed and its original PAM lifetime is retained.

FNRDP 2027.1-2 normally ends remote control through the password PAM
account hook. Its physical-login filter skips the fingerprint PAM service.
When the authenticated seat0 desktop still has an active FNRDP connection,
FLLM asks the root-only FNRDP seat broker to take over that account. The
broker must confirm success and the account's active marker must disappear.
FLLM checks the pinned desktop again after that wait, before unlocking it.
Failure keeps the greeter available. A local desktop without an active
connection needs no broker.

For the 2027.1-3 regression test, start a desktop locally and record its
logind session, leader, compositor, shell and physical output layout.
Connect from the FNRDP client and wait for a live remote desktop. Leave
the client connected while signing in at the physical greeter. Verify
the host records `physical-takeover`, the connection closes and the same
desktop presents fresh frames. Check both screens, positions, scales and
actual resolutions and refresh rates. KWin can reassign mode IDs.
Repeat 20 times, then use an enrolled finger and repeat with a password.
Do not close the RDP client to trigger recovery.

After successful activation, greeter cleanup does not launch a replacement
compositor. It waits for the retained session's removal before starting a new
greeter, provided no other desktop is active. Failed authentication or reuse
validation leaves the current greeter available. The session-owner D-Bus type
is explicitly registered for the identity reads.

Validation: all 18 report/reuse/lifecycle tests passed locally and on Linux;
the daemon built successfully. A read-only probe using the generated Qt
accessors verified the live retained session. A real physical password login
on 2026-11-16 then reused the original FNRDP session, leader and compositor;
the physical VT remained that of the original desktop. Greeter cleanup
completed without starting another greeter or opening another desktop session.
Logout-to-greeter, cold-boot repetition and broader RDP scenarios remain for
follow-up testing. Existing failed-attempt session remnants were not removed.

## Localized presentation and bidirectional text

The title, error icon's accessible name, Close button, retry instruction,
explanations and original-details heading are translated in all 98 supported
language/region catalogs. The UI chooses explanations from FLLM's named helper
and desktop exit-code namespaces; an arbitrary program's numeric exit code is
not assigned a helper meaning. Other errors retain a translated general heading
and their original details. Original diagnostic text, including FLLM's transport
report and third-party messages, stays in its original language. It is not
rewritten or used as authentication authority. The original report is still the
exact acknowledgement key.

The popup's content mirrors for RTL languages, with the icon on the right and
Close centered in both directions. Translated labels use explicit direction-aware alignment.
Technical details remain plain, selectable text. Untrusted directional controls
are removed from the displayed copy; first-strong paragraph isolates and separate
LTR ASCII diagnostic runs preserve numbers, paths and English fragments within
Hebrew/Arabic paragraphs. The retained original is unchanged. The existing
Kirigami wheel handler and native touch scrolling are preserved.

Validation on 2026-11-17:

- All 392 catalogs passed extraction, gettext, placeholder and markup checks
  (13,524 current messages across four domains).
- KDE's installed translation loader loaded the new title from all 98 catalogs.
- The actual QML presentation harness passed helper/desktop code distinctions,
  unknown messages, mixed Hebrew/English/path isolation, hostile direction
  controls, unchanged originals and live Hebrew/English retranslation.
- The greeter rebuilt successfully. Private virtual-KWin/mock-backend English,
  Hebrew RTL and compact Hebrew rendering/dismissal tests passed. Screenshots
  are synthetic UI evidence, not a physical-input or real-login test.
- Nothing was installed and no working service or desktop was restarted.
  Linguistic validation by native speakers remains useful, especially for
  less commonly used languages; catalog completeness is not that validation.

To run the focused QML check after staging catalogs:

```sh
cmake -S tests/translations -B build-translation-tests
cmake --build build-translation-tests
LANG=en_US.UTF-8 LANGUAGE=en_US QT_QPA_PLATFORM=offscreen \
XDG_DATA_DIRS="$PWD/fakeroot/usr/share:/usr/share" \
build-translation-tests/failure-presentation \
  "$PWD/src/frontend/greeter/qml/FailurePresentation.qml" \
  "$PWD/fakeroot/usr/share/locale"
```

Use a translation-enabled locale; KDE deliberately bypasses catalogs under C.
The greeter's mock UI test additionally accepts `FLLM_TEST_FAILURE_TITLE` and
`FLLM_TEST_FAILURE_RTL` to require the expected localized title/direction. These
checks and screenshot capture are confined to `--test`.

## Completed FluffSetup compatibility

When both Wayland and X11 session lookup fail, the exact automatic-login account
`fluffsetup` with session `fluffsetup.desktop` (or the supported extensionless
`fluffsetup` spelling) falls back to the greeter without adding a failure dialog.
An informational journal entry records the ignored setting. This does not clear
any existing failure report or edit configuration. An installed setup session
still launches normally, and its actual authentication/startup failures remain
visible. Missing sessions for other accounts or other session names retain the
normal error dialog.

This is compatibility for stale first-boot settings, not proof that setup
completed. FluffSetup must still remove its own automatic-login configuration
from the current FLLM paths and legacy migration sources during successful
cleanup. The focused policy cases and existing report/reuse/lifecycle suite
pass (19 tests); installed first-boot/update validation remains pending.

## Disappearing logind objects (2026.11-7)

A short-lived same-account helper can disappear between ListSessions and its
property read. FLLM now reads each session's properties in one GetAll exchange
and retries the complete inventory only for the exact UnknownObject error.
The Rust policy allows at most three scans and refuses results after six seconds.
Other transport errors, malformed data and ambiguous desktops remain errors.

A desktop observed before an unrelated object disappears is retained across
retries. Authentication-time revalidation also retains the original desktop pin:
account, UID, seat, type, local status, service, VT, leader, session birth, ID,
object path and logind owner must still match (online/active are both live).
Disappearance or replacement of that desktop cannot become a fresh launch.
The original unique bus owner is addressed and checked throughout each scan.
Existing authentication, activation and greeter-cleanup ordering is unchanged.

See `tests/reuse-inventory/README.md` for the actual-transport fixture and the
2026-11-19 dev-vm results. FNRDP has independent discovery code; this change does
not establish or fix the cause of an RDP-created empty desktop.
