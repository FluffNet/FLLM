# Login failure reporting (Needs localization)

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
  exact details and dismissal, then exits. Optional `FLLM_TEST_FAILURE_IMAGE`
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

The existing password-authenticated reuse path now accepts a single matching
`fnrdp-host-session` desktop as well as `plasmalogin`. It checks account UID,
seat, graphical session type, local status, live state and nonzero VT, leader
and birth timestamp. Ambiguous or unsuitable desktops are refused rather than
starting a duplicate. The original identity and logind owner are rechecked after
authentication. No session is renamed and its original PAM lifetime is retained.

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
