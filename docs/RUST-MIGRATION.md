# Rust/QML migration - in progress

Target: all application logic in Rust, QML retained, and C++ restricted to
necessary Qt/KDE/Wayland binding glue. This is not yet a completed conversion
or a ready-to-install release. Draft PR #5 (2026.12-1) remains the work branch.

The preserved baseline is `16a1ae19`. Existing fixes and their regression tests
are acceptance requirements, not optional cleanup during the migration. Passing
a build does not authorize a working-machine installation.

## Current ownership boundaries

The standard-library Rust core uses system XKB, zlib and libc. Rust owns
candidate strings, keyboard maps/states, compose resources, prompt responses,
request generations, account records, keyboard selection and lockout state. Qt adapters synchronously copy borrowed
text and never retain it across mutation or destruction. QObject lifetime owns
each Rust handle through an explicit destructor. QML is unchanged. UTF-16 is
preserved at the Qt boundary, including non-BMP characters.

The helper has a separate Rust library linked to system Linux PAM. The original
helper and conversation remain in use. Rust owns the original PAM handle and
PAM environment copies. Failed close/end is not reported as successful cleanup;
a second start cannot overwrite a live handle. The installed PAM policy stack is unchanged. Original service selection,
authenticate/account ordering, configuration/credential/open ordering and cleanup
now run in Rust on that same handle. Original conversation
prediction, exact response matching and response retirement now live in Rust.

Migrated so far:

- Candidate storage/replacement and overlay state, long-press timer state,
  release/repeat decisions and echo accounting.
- XKB compose context/table/state ownership and dynamically sized results.
- Physical-keyboard received-descriptor ownership, bounded keymap loading,
  map/state replacement and missing-map handling. Qt retains keysym-to-QKeyEvent
  conversion and Wayland-generated binding glue. Received maps are capped at
  16 MiB, read without changing the shared descriptor offset, and must contain
  a terminator within the advertised bytes. A rejected map disables local
  interpretation until a valid replacement; raw protocol keys still forward.
- Greeter layout validation, system XKB compilation, key labels/composition,
  profile generations/readiness, panel visibility, display pinning and idle
  activity coalescing.
- Accent candidate ownership and locale-priority merging. All 22 packaged JSON
  tables retain their exact candidate order through the Qt parser/Rust adapter;
  file reads are now bounded to 1 MiB with a maximum-plus-one check.
- User/session picker inventory, login-shell and UID-range filtering, display
  ordering and duplicate-name disambiguation. KDE discovery, localized labels
  and locale-aware collation remain framework adapters.
- Bounded system emoji dictionary decompression/decoding and category ownership.
- Existing retained file-descriptor ownership, same-open-description cloning,
  one-time transfer, move and teardown, using Rust `OwnedFd`. Qt adapters hold
  the opaque owner; no tty pathname is reopened to substitute for an allocation.
- Dormant prefix-query and text-expansion policy/state. Both remain disabled.
  Native Qt Unicode whitespace classification and UTF-16 lengths are preserved.
- Greeter display-selection policy.
- Lockout tally interpretation, checked deadline arithmetic, read-only policy
  traversal, protected tally reads, Linux NSS lookups and reply freshness. Linux
  NSS structures/open flags are never used with a different platform ABI.
- Owned account lookup fields using reentrant Linux NSS calls; retained original
  home/config descriptors and bounded, owned, nonsymlink preference-file reads.
  These lookups do not change original-desktop verification or grant authority.
- Keyboard preference validation, saved display priority, ordered locale
  selection and imported-shortcut filtering, with KDE format/Unicode adapters.
- Greeter keyboard-controller selection generations, queued changes, confirmation,
  one-time fallback, layout history and rejection of delayed retired replies.
- Original Wayland input-context text, positions, hints and serials. Context
  replacement cannot carry old text/state into the next context; Rust-owned text
  is erased on replacement/destruction.
- Original PAM prompt prediction, exact response identity and one-time response
  consumption, including account password-change and unknown-module prompts.
- Original PAM conversation batch dispatch, notification ordering, original
  request decision and response-array transfer. Qt supplies local-encoding
  conversion and the existing request transport. Temporary Rust responses are
  erased, cancellation rejects the batch, and a callback cannot merely assert
  completion without supplying the original matching responses.
- Helper transport framing and per-start generation authority. The wire remains
  native-endian signed 64-bit length plus the unchanged Qt payload, capped at
  16 MiB. Fragmented headers/bodies are accumulated exactly; invalid lengths and
  partial EOF refuse. Qt socket notifications never wait on a partial inbound
  frame. Each start has a fresh nonreusable ID and one original bound connection.
- Owned prompt response buffers with explicit erasure; original-request
  completion and retired-generation rejection.
- PAM response-array packing, partial-allocation cleanup and native handle
  ownership. System PAM retains ownership of a successfully returned response
  array, allocated with its required libc-compatible layout.

Concrete defects corrected during this work:

- Replacing a nonempty authentication request left its old QObject prompts
  attached to the parent. Replacement now clears/disconnects/retires them after
  notifying QML, including replacement by another nonempty request.
- The old PAM conversation indexed an array of structures as an array of
  pointers (`resp[i]->resp`). A two-response dummy reproduction triggers an
  AddressSanitizer stack-buffer-overflow. The Rust packer returns the required
  contiguous structure array, cleans every partial allocation, and rejects an
  invalid batch before altering request state. The need for a new UI request
  is accumulated across the whole PAM message batch.
- Enabling automatic response completion after a request already existed did
  not connect its prompts. Connections now remain present, with Rust checking
  the current mode and original request generation. Completion occurs once.
- Failed `pam_get_item` could return an uninitialized pointer. It now returns
  null with the actual failure retained. A successful close updates open state;
  a failed close does not claim closure.
- A malformed/missing physical keymap could reach XKB operations with a null
  state. Bounded owned loading now rejects it, closes its original descriptor,
  safely forwards uninterpreted keys and accepts a later valid replacement.

- The shared authentication server retained rejected sockets and owned accepted
  sockets beyond their original Auth object. Accepted sockets now belong to that
  original helper object; rejected/unclaimed/disconnected sockets are retired.
  An unclaimed handshake expires after five seconds without imposing a timeout
  on an accepted helper's interactive password conversation.
- Short helper framing could misinterpret a partial length, while closed partial
  messages could wait forever. The decoder and socket bridge now handle both.
  Malformed prompt counts/types are rejected before constructing UI requests.
- Original final diagnostics are drained before process-finished notification,
  including bytes still queued in the kernel when Qt reports child exit. The
  initial new adapter failed this regression; a zero-wait socket poll corrected
  it. Retired generations can supply diagnostics, never new authentication.
- The migrated PAM wrapper no longer retries `pam_end` after a failed end.
  Linux-PAM can have already dismantled module state before returning failure
  ([upstream implementation](https://github.com/linux-pam/linux-pam/blob/master/libpam/pam_end.c)).
  The original failure remains failure; subsequent operations/start are refused,
  and destruction cannot repeat end. No cleanup success is inferred.

These findings do not establish the cause of Harry's reported slow growth.

## Fix-preservation matrix

| Existing behavior | Preserved implementation/evidence |
| --- | --- |
| Verify the original desktop before reuse; unrelated logind disappearance must not cause duplicate creation | `session_reuse.rs` and `ReuseInventory` remain unchanged. The actual Qt private-bus race fixture passes on the Rust candidate. Original disappearance, changed leader, ambiguity, denied/malformed properties and bus loss still refuse. |
| Greeter cleanup must not take the screen back; wait for stop jobs before restart | The original completed-stop boundary in `greeter_lifecycle.rs` remains intact; Rust now also sequences startup through it. Login/reuse/lifecycle tests pass. A new real physical-login/RDP trial is still required after the helper migration. |
| Detailed errors, explanations, centered Close, KDE error icon, all languages and bidi text | Existing failure policy, QML, catalogs and dialog behavior are unchanged; the Rust library also imports the migrated display state. All 98 language/region catalogs across four domains pass the translation audit. The actual mixed Hebrew/English QML presentation fixture passes, including live Hebrew/English retranslation, original diagnostic retention and directional isolation. |
| Only silence the exact removed FluffSetup automatic-login session | Existing bounded check and positive/negative tests remain unchanged and pass. Other automatic-login errors remain visible. |
| Normal key hold repeats; Alt-hold opens accents; compose/dead keys still work | Actual keyboard/private-Wayland fixture passes regular repeat, Alt-hold, short press, candidate selection, compose/dead keys and context teardown; a compose sequence beginning during pending Alt-hold is also tested. |
| Hide/focus, language switching, display selection, keyboard tools and shortcut callback lifetime | Existing keyboard fixture suites pass through the Rust adapters, including Hebrew/Russian layouts, dead-key cancellation on profile replacement, stale serial refusal, panel hide and shortcut destruction. |
| Wallpaper plugin/config ownership and original-output retirement | Existing ownership and removal code is unchanged. The migrated candidate passes synthetic output removal after Qt window migration while preserving the other output. |
| Delayed greeter activation and window-registry pruning | Existing QML activation guards/registry cleanup remain unchanged. Actual QML activation, changed selection and queued-destruction regression passes. |
| Normal shutdown with live views | Greeter and wallpaper both exit normally in the stock virtual-KWin fixture. |
| Allocator settings and bounded diagnostics | Service settings and Rust diagnostics remain unchanged; diagnostics tests pass. They are not a live-memory cap or proof of repaired graphics-buffer retention. |
| Settings gutter and small-window scrolling | KCM QML/layout is unchanged. No scrolling implementation is replaced or layered during this checkpoint. |

## Validation scope

Builds and tests run in a private dev-vm source/build tree. No installed service,
PAM policy, user desktop, wallet configuration or shy-pc installation is changed.

- Full application build, including greeter, helper, daemon, wallpaper, settings
  modules and bundled keyboard.
- Rust core and fake-PAM lifetime tests, actual Qt prompt-retirement/response ABI
  tests, existing login-failure/reuse/lifecycle and memory-diagnostics tests.
- Seven keyboard/configuration/tool/shortcut/lockout suites and the actual
  keyboard/private-Wayland protocol fixture.
- Root-only lockout comparison with system `pam_faillock` using temporary private
  policies/tallies. Installed failure tallies are not modified.
- Two explicit system-PAM ABI/lifetime fixtures use temporary `pam_permit`/
  `pam_deny` policy stacks and a literal fixture identity. They test failure,
  original-handle operations, environment ownership and end. They are not real
  password authentication, logind registration, wallet or login evidence.
- Original-desktop private-bus regression; actual QML queued teardown;
  unrelated-output wallpaper preservation; normal application exits.
- The Qt original-PAM-conversation ABI test passes. All 864 combinations in a
  differential prompt-classification test agree with the original Qt expressions.
  Mismatched response rows fail before any response is consumed; tests use dummy
  submissions and do not authenticate. The expanded corpus exposed and corrected
  a migration mismatch for Unicode long-s caseless matching before acceptance.
- The earlier 11 configured CTest suites passed with the migrated models and accent data,
  including the actual keyboard protocol fixture, repeated session-model rebuild,
  original candidate tables and the KCM smoke test. The seven standalone
  keyboard/controller/configuration suites also pass at their last affected step.
- The picker previously used a short-circuiting search to assign duplicate-name
  ordinals, producing repeated index 2 for three same-name sessions. Rust counts
  all matching predecessors; repeated Qt model rebuilds verify distinct labels.
- Frozen source `c87b4095` was rebuilt from its checksummed source archive in a
  fresh dev-vm tree. Its six affected CTest suites and real QML bidi fixture pass.
  The QML translation fixture requires a UTF-8 locale; SSH's C locale suppresses
  gettext translation and is not a valid localized-presentation test environment.
- A frozen `c87b4095` 200-cycle virtual output-loss run completed without a safety
  stop, followed by 120 seconds settling. Final cgroup memory was about 325 MiB
  greeter, 332 MiB wallpaper and 136 MiB compositor. This predates subsequent
  conversation/controller migrations and is not final-candidate endurance proof.
- A first 100-cycle virtual output-loss Rust candidate completed without a
  safety stop, followed by 60 seconds settling. Final cgroup memory was about
  308 MiB greeter, 319 MiB wallpaper and 132 MiB compositor. This was an earlier
  migration checkpoint, not the final helper/keyboard candidate, and does not
  prove an overnight plateau or physical hardware/RDP behavior.

Private detailed logs remain on the test host. The earlier 11-second endurance
runs use pre-migration images and must be reported separately from Rust results.

## Remaining conversion and acceptance work

The earlier keyboard, settings, manager, seat, helper, startup and privileged
file-operation batches are now implemented in Rust. The remaining C++ review is
about native Qt/KDE/Wayland effects, QObject lifetime and configuration/variant
conversion; do not count a renamed adapter as migrated application policy.

- Finish the Qt-effect boundary audit and remove any remaining application
  decisions that can safely move without changing native framework behavior.
- Fresh final-source builds, corresponding source/license packaging and
  AddressSanitizer checks of reentrant native adapters.
- Real login/logout and reuse acceptance on dev-vm, plus final-candidate keyboard,
  RTL UI and endurance measurements. These are required before install readiness.

Do not describe this checkpoint as a full Rust port or ready to install. Slow
remaining greeter growth, the recurring physical-output trigger, Intel/i915
retention and candidate RDP validation remain distinct open questions.


### Helper transport/conversation continuation

The full dev-vm build and 13 configured suites pass at the transport/cleanup
checkpoint, including the Rust conversation batch dispatcher and subsequent
Qt observer-destruction guards. New actual Qt/kernel fixtures use a Rust sleeping child with no PAM,
credentials or desktop launch. They cover 200 rejected connections with no FD
accumulation, original socket destruction, duplicate/restarted IDs, partial
HELLO responsiveness, partial bound-message EOF, unclaimed-peer timeout,
malformed payload refusal, immediate observer destruction, and queued diagnostics
versus retired authentication.
The Rust PAM tests cover failed end without a second call. These are isolated
ownership/transport tests, not an installed login or real password trial.

Frozen `52095ea4` was separately rebuilt from its checksummed source archive in
a new dev-vm directory; all 11 suites passed. The completed pre-Rust long-run
measurements are in `OUTPUT-LOSS-MEMORY.md`. The existing fix-preservation matrix
remains required for the final candidate, including actual desktop/login tests.


At this checkpoint the 67 Rust core tests also pass optimized. Both explicit
private system-PAM permit/deny fixtures pass after the end-retirement change.
The actual private-bus original-desktop race fixture, QML queued teardown,
original-output wallpaper removal and normal greeter/wallpaper exits were rerun
against the rolling candidate and passed. No new physical login/RDP claim is made.


The following ownership/keyboard checkpoint passes the full application build
and all 15 configured CTest suites. New native descriptor tests check CLOEXEC,
shared offsets, retained aliases, one-time transfer, move/self-move and peer EOF.
Prefix/expansion compatibility checks cover original Qt extraction, custom
prefix/minimum settings, Unicode whitespace, Hebrew, surrogate-pair lengths,
longest matches, cancellation and reset while explicitly requiring both
unfinished features to remain disabled.


The keyboard-input/PAM-ordering checkpoint passes the full dev-vm build and all
16 configured suites. The input-policy differential fixture checks all 30,720
hint/purpose/capitalization combinations against the original Qt behavior,
plus mixed Hebrew/Japanese/emoji selections, replacement/style offsets and key
forwarding. Checked Rust ranges reject negative style lengths and avoid signed
overflow for malformed replacement offsets. Null-window notifications cannot
dereference a detached keyboard item. Actual private-Wayland regressions pass.

The original PAM backend previously skipped credential deletion when establish
succeeded but configuration/open failed, and unconditionally reported successful
close after ignoring actual close/delete results. Rust now attempts deletion of
its established credentials even on failed opening, retains the first actual
cleanup failure and prevents repeated cleanup side effects. Configuration item
failures now stop opening instead of being ignored. Fake-PAM tests inject each
configuration failure and independent close/delete failures. The original
conversation data also now outlives pam_end/module teardown. These checks are
isolated evidence, not a new real password/desktop compatibility claim.


### Original helper and pending-greeter continuation

The full private dev-vm build and all 17 configured suites pass after moving
original helper argument/startup decisions and post-PAM environment ownership
to Rust. Missing, partial, malformed, wrong-opcode or trailing manager replies
cannot authorize session opening. Auth-only success still performs no session
open. One helper setup cannot execute authentication twice. Qt/native environment
tests preserve original VT/display selection, canonical NSS identity fields,
Unicode and PAM-provided entries (including a dummy wallet-path value); they do
not exercise the wallet itself. Both temporary system-PAM permit/deny fixtures
also pass through the migrated ordering with no real credentials or installed
policy changes.

Pending greeter start/stop generations now live in Rust. Duplicate start before
ready is refused; stop covers the pending helper, and delayed old-generation
completion cannot affect its replacement. This supplements, and does not replace,
the existing completed-stop-job and original-desktop reuse safeguards.

Expanded actual Qt/QProcess tests exposed a notifier crash when an error observer
immediately destroyed Auth during process-start failure. The process bridge now
defers destruction of the already-stopping original QProcess until its current
notification unwinds. Request replacement and crash/error callbacks also guard
against immediate observer destruction. The reproducer and deferred-object
cleanup checks pass after the correction. The first failing run is retained
privately; it is separate from the output-loss memory investigation.

All 392 translation catalogs pass again. The original reuse, restart/error policy,
error-dialog QML and KCM layout sources are byte-identical to the pre-migration
fix baseline. The initial source-archive check correctly refused before an archive existed;
the subsequent complete frozen-source build and license/archive validation pass.
This remains a partial port, with no changed installed services or new real-login
acceptance claim.

### Settings filesystem continuation

The existing KAuth action surface now calls Rust for fixed-file synchronization,
reset, wallpaper descriptor copying, ownership migration and the existing
credential-dropped worker. Qt only converts the authorized QVariant arguments and
retains their original descriptor objects through the synchronous call. The root
configuration path remains a build-time constant. The worker does not introduce
another service or desktop launcher.

The port corrects two inspected persistence defects: an omitted synchronized
setting attempted to remove the configuration directory instead of that named
file, and wallpaper/write failures could return success. Original wallpaper open
descriptions are duplicated with CLOEXEC, retain their offsets, and cannot be
replaced by later pathname changes. Copies use fixed-size buffers, complete short
writes and propagate read/write/flush failures. Existing openat2 confinement and
symlink exclusion during ownership migration remain; ownership changes use the
retained inode rather than a subsequently replaceable directory entry.

The full dev-vm build and all 18 configured suites pass. The Rust core has 89
active tests plus one explicitly ignored privileged fixture. Six new ordinary
filesystem tests cover omitted files, Unicode, unrelated files, original offsets,
replaced paths, descriptor roles, path escape, interrupted reads, partial writes
and failed writes/flushes. The actual Qt/KAuth bridge fixture checks fixed-path
selection, original descriptor retention and error propagation. The explicit
root-only test separately passed with temporary directories and the system nobody
identity: the original worker dropped privileges, the parent stayed root and an
unrelated symlink target remained unchanged. No installed greeter home, policy or
service was touched. Child work still uses the existing fork model; this is not a
claim that arbitrary post-fork native libraries are async-signal-safe.

Frozen checkpoint `42e019d3` also passed a fresh complete-source build, all 17
then-configured suites and the corresponding-source/license/archive validation.
Queued greeter teardown, output-migration and ordinary client-exit fixtures pass
against its exact binaries. Its separate 1,000-cycle, 11-second virtual-output
endurance run is in progress; do not describe it as completed evidence.

### Original session child and VT continuation

The original QProcess launch now freezes its command, path, namespace inputs and
stop policy in Rust. Child-side stdin setup, session leadership, controlling
terminal, namespace entry, NSS lookup, PAM/account supplementary groups,
credential drop and home-directory change are also Rust-owned. NSS remains after
namespace entry. The original PAM handle, environment and bounded error transcript
remain separate and unchanged by this step. This is the same original process
launch, not another launcher or authentication conversation.

Native VT allocation/switch operations now retain OwnedFd values in Rust. The
original automatic-cleanup versus manual-controller distinction is preserved.
Manual signal handlers are installed before VT_PROCESS is requested; the previous
ordering briefly allowed a default signal disposition. Handlers use only the
original native operations and preserve errno. Failed mode queries no longer
permit activation based on a guessed mode. The cosmetic clear sequence uses its
actual byte length rather than sizeof(pointer). None of this establishes separate
physical-safety or compositor provenance guarantees.

All 19 configured dev-vm suites pass. The 96 active Rust core tests also pass
optimized; two privileged tests remain explicitly ignored by default. New tests
cover original X11/Wayland command formation, Unicode/spaces, class-specific
timeouts, frozen single-use configuration, automatic/manual VT cleanup ordering,
interrupted activation and failure before later credential operations. A separately
invoked root-only original-child fixture passed: it used the system nobody account,
no VT/PAM/desktop, preserved parent credentials and exercised stdin descriptor zero
without leaking CLOEXEC into the child interface. Namespace order and injected
failures are simulated, not real configured-namespace compatibility evidence.

The frozen `42e019d3` original-desktop race fixture passed all eight private-bus
cases again, including unchanged pin after an unrelated disappearing session.
Its endurance run predates this session/VT checkpoint and remains in progress.
Real console login, VT switching, logout and RDP acceptance are still outstanding.

### Seat observer continuation

Rust now owns original seat registrations, duplicate suppression, asynchronous
property revisions, active-creation tokens and shutdown retirement. The minimal
Qt D-Bus observer subscribes before reading, parents pending watchers to their
original node, rejects non-boolean values and re-reads invalidated properties.
Initial inventory cannot recreate a seat removed by a newer event, and an old
path-removal or property reply cannot change its replacement. The original
manager still owns the existing Seat/Display objects; this does not add another
launcher or change desktop-reuse authorization.

The inspected prior code could create a fresh Seat for a repeated true
CanGraphical notification, overwrite an existing map entry, and leave the older
QObject/desktop resources alive. Pending property/list watchers and system-seat
objects also lacked lifetime parents. Duplicate creation now refuses, and explicit
manager teardown retires Rust state before destroying its Qt children while Rust
is still alive. Temporary tombstones are discarded after initial enumeration;
10,000 simulated distinct seat add/remove events leave no retained rows.

The actual private-bus fixture passes delayed initial replies, duplicate property
notifications, invalidation refresh, malformed values, retired generations and
pending-watcher destruction. The first fixture used Qt's same-connection shortcut,
which cannot supply the intended delayed reply; it is retained as failed fixture
evidence and was corrected to use separate actual bus connections. No real seat,
VT, PAM session or desktop was created by that fixture. All 20 configured suites pass in the final full dev-vm build; no physical
seat-hotplug compatibility claim is made. This fixes a concrete ownership defect but is not evidence that it caused
Harry's slow growth. Remaining Seat/Display sequencing still needs migration and
real-login/cleanup acceptance.

### Display attempt continuation

The original Display now keeps start/stop generations, queued greeter starts,
login-attempt state, password ownership and separate reuse activation in Rust.
The existing exact original-desktop resolver and cleanup decision remain the
source of reuse policy. Authentication alone never marks the desktop activated.
A queued start from a retired display or a delayed cleanup timer from an older
login cannot act on a replacement. A second login cannot substitute its response
socket into the original attempt. Rust's owned password buffer is wiped on
retirement; this does not claim erasure of every Qt or PAM copy.

Qt object teardown now disconnects replacement-producing callbacks and destroys
original children while their Rust owner is still alive. Synchronous callbacks
around lookup, authentication setters and stopping are guarded against immediate
object destruction. The original socket serialization bridge uses scoped stream
ownership and a guarded original socket; null autologin response sockets and
already-destroyed peers are not dereferenced.

All 26 failure/lifecycle Rust tests pass locally. The dev-vm full application build
and 21 configured suites pass, including a new actual Display/Qt fixture covering
retired queued starts, deliberate destruction without replacement, immediate
observer deletion, invalid login and removal during discovery. That fixture uses
inert seat/greeter effects and no credentials, VT, PAM or desktop. It is not an
installed login test. The initial fixture did not compile because of a Qt/X11
name collision and a private Session constructor; those test-only mistakes were
corrected using the actual public session loader. Real console acceptance remains
outstanding and installed services remain unchanged.

### Greeter startup policy continuation

The greeter entry keeps stock KDE configuration, look-and-feel and activation
APIs, with startup sequencing, locale/keyboard environment policy, activation
filtering, directory creation and environment ownership in Rust. The original
systemctl stop-job completion safeguard is called unchanged before replacement
startup and on shutdown. SIGTERM is now delivered through KDE's existing event
bridge instead of calling Qt directly from a native signal handler. Unused
inherited startup helpers and declarations were removed; no targets or wrappers
used by the user's Plasma desktop were changed.

The shared environment adapter is now used by both the original PAM helper and
greeter entry. It preserves PAM/wallet-related variables, existing empty-key
semantics, UTF-16/UTF-8 strings, locale fallback and the exact shell/confinement
filters. KDE's activation job supplies only a finished notification, not a success
result; this port does not claim stronger underlying service confirmation.

The full dev-vm application build and all 21 suites pass. There are 104 active Rust
core tests plus two explicitly ignored root fixtures, and 29 failure/startup
lifecycle tests. Actual Qt comparisons cover original environment conversion and
filter/drop behavior; isolated Rust ordering checks cover preparation failure,
cancellation and cleanup after an event-loop failure. No installed greeter startup
or desktop login is claimed by these fixtures. An initial visibility-edit compile
failure was corrected before this successful build.

### Retiring seats and original selection

Seat removal now retains its original Rust retirement token until the old Qt
Seat's complete child teardown. A new graphical notification cannot start an
overlapping replacement while old cleanup can still switch/stop resources. A
late destruction callback cannot retire a newer token, and manager shutdown
prevents reentrant creation. The actual Qt SeatManager fixture passes duplicate
creation, removal during construction and reentrant callbacks during destruction;
its Seat is inert and creates no desktop. Current graphical-state decisions and
late/incorrect retirement tokens also have isolated Rust coverage.

The selected desktop's full reuse pin and type now belong to the individual
Display attempt, rather than mutable fields shared by all Displays on a seat.
Revalidation receives that original pin explicitly. Original inventory checks,
including bounded unrelated-disappearance retries, remain unchanged. A failed
authentication cannot be followed by accepted success on that same attempt.
The attempt tests cover independent simultaneous selections and reject activation
without authenticated state and retained selection evidence.

Desktop-file suffix/type decisions and parsed fields now live in Rust. KDE still
loads and localizes the .desktop entry; each selection retains the values parsed
for that selection. Shared KDE cache changes cannot replace the command in an
already-selected definition. Qt copy/move and actual public-loader checks pass.

The full dev-vm build and all 22 configured suites pass. There are 107 active Rust
core tests plus two explicit privileged fixtures, and 30 failure/lifecycle tests.
The initial additional D-Bus fixture build omitted its generated type include;
that test-build configuration was corrected before the successful runs. These
results do not establish real console hotplug, new physical login or RDP behavior.

### Original X11 authority ownership checkpoint

The optional existing X11 helper now retains its authority descriptor and cookie
in Rust, using system Xau for the unchanged wire file format and kernel entropy.
A replacement pathname cannot become the writer or be removed as the original
file. Failed setup remains failed, descriptors are close-on-exec, and write,
flush and close failures are checked. Only the X11 helper links this library.
Three native Linux tests read the resulting records with system Xau and cover
permissions, cookie identity, retained descriptors, replacement and invalid input.
The complete private dev-vm build and all 23 configured suites passed. These
checks are not an installed Xorg login or a physical-display compatibility claim;
X11 process/readiness supervision is still being converted separately.

### Original rootless-X11 child checkpoint

The existing helper now owns its server, session client, setup/stop scripts and
readiness pipe in Rust. Qt retains KConfig command decoding, signal integration
and timer delivery. Console stdin is inherited as before. Readiness is bounded,
partial/malformed/closed pipes cannot start a client, setup completes before the
client, and cancellation prevents queued readiness from becoming a launch.
Cookie records are written before starting Xorg, then updated to its reported
display. Only original unreaped children are signalled; normal shutdown waits
for their observed exit and runs the existing stop script. Unconfirmed child
termination remains an error, including the uninterruptible-kernel limitation.

The first CTest run exposed an inherited CTest log descriptor. Child exec now
marks inherited descriptors close-on-exec and passes only the server's original
readiness writer. Seven Linux authority/process tests pass, including real
pipes/processes with a nongraphical displayfd fixture, failed exec, EOF,
malformation, expiry, queued cancellation, setup failure and server loss. The
full build and all 23 suites pass. This is not a real Xorg/DRM login acceptance;
that compatibility check remains required. Existing Wayland paths are unchanged.

### Wire, settings, inventory and callback checkpoint

The unchanged greeter QDataStream protocol now has a bounded incremental Rust
reader. Partial messages cannot publish values, declared lengths are checked,
retired channels cannot process queued login work, and Rust-owned credential
buffers are erased on consumption/retirement. Qt keeps the local socket and
string codec. Actual Qt-generated messages, every split boundary, null strings,
large declarations, mixed Hebrew/English diagnostics, acknowledgement and
observer destruction pass. This does not claim erasure of Qt/PAM-owned copies.

Manager first-login/autologin selection and greeter launch environment policy
now live in Rust. The original per-seat precedence and retained-error behavior
are preserved. Greeter restoration separately requires the original reused
session's confirmed removal and a known idle seat. Bus errors are not logout.
Subscription precedes the initial read; original generation tokens reject stale
watchers. Stock sd-login observation retains unknown on failed class/type reads
and distinguishes ENODATA from an unknown seat. This is only startup observation,
not authentication, reuse or physical authority. The system API semantics are
those of [sd_seat_get_active](https://www.freedesktop.org/software/systemd/man/latest/sd_seat_get_active.html).
The existing non-logind fallback is retained. Real seat restart/logout validation
is still required; these new state/classification checks are isolated evidence.

Public DisplayManager records now have original immutable Rust rows and tokens.
Duplicate registration no longer grows the list, removal cannot invalidate an
iterator, and deferred destruction of an old Qt adapter cannot unregister its
replacement. An actual private-bus fixture verifies those cases, independent
seat filtering, original user identity and deletion during a removal callback.
These public records do not become logind reuse proof.

KCM catalog/filter state, original wallpaper source descriptors, bounded config
reads, helper launch options/environment, and asynchronous settings completion
now live in Rust. KDE retains config parsing, localized metadata and Qt's original
BOM/line-ending codec. Real Qt descriptor/BOM checks cover retained originals and
UTF-8/16/32. Partial wallpaper read failures stop before saving; unreadable existing
sync inputs cannot silently become a reset request. Late save completion cannot
clear newer edits, including edits during completion callbacks; original failure
keeps Apply pending. That completion ordering has isolated Rust tests, not a real
privileged System Settings interaction claim.

Two additional keyboard defects were reproduced with the actual client bindings
on a private Wayland compositor: 1,000 repeated grab requests delivered one press
1,001 times, and deleting the plugin in a key callback still forwarded that key.
Rust now owns idempotent grab/retirement state; Qt uses guarded original object
references and unique connections. Retired contexts reject delayed state updates.
Both original counterexamples now pass, alongside normal repeat, Alt-hold,
compose/dead-key, layout and repeated context-release regressions. Committed
candidate text was also removed from optional debug output.

The non-forwarded Auth child path previously kept unconsumed QProcess output
buffers for its full lifetime. Its event adapter now drains them. A nongraphical
Rust child writes 64 MiB of dummy stdout/stderr; the original helper-lifetime
fixture verifies both buffers are empty and the same child remains alive until
normal stop. Production greeter/session callers already select forwarded output,
so this finding is not presented as the source of Harry's greeter growth.

The complete dev-vm build and all 29 configured suites pass at this checkpoint.
Initial new-test failures exposed build-directory protocol-generation collisions,
a Rust Drop reset compile error, a shared-header include omission, and preserved
transfer timestamps selecting stale objects. These were corrected. The final
rolling-tree build uses refreshed copied-file timestamps; a separate fresh
complete-source build remains part of candidate validation. Existing QML,
translation catalogs, PAM policy files, wallpaper allocator/diagnostic settings,
FluffSetup suppression and original desktop-reuse validation are unchanged.
No installed service, wallet configuration or working desktop was changed.

### Settings-source accumulation and overlay continuation

The original settings singleton getter appended its configuration sources on
every call, before returning the already-created instance. An isolated test
against dev-vm's actual KConfig reproduced growth from one retained source to
two on the very next call. Construction now runs once; explicit settings load
and save APIs are unchanged. A 10,000-read regression requires the same object,
source list and settings values. Output recreation calls this getter, so this
is a concrete accumulating resource, but it does not establish the size or
cause of all observed memory growth. The still-running frozen `42e019d3`
endurance test predates this fix.

The actual private-Wayland keyboard fixture also reproduced a multibyte
replacement error: Alt+Shift+3 on the GB layout committed `£`, then selected
`$` with a deletion of one byte instead of the required two. Rust now computes
the exact UTF-8 deletion length, rejecting malformed UTF-16. The regression
requires the original base commit, two-byte deletion and replacement commit
in order. Plain repeat, Alt-hold, compose and context-retirement tests remain.

Overlay state now carries a Rust revision so cancellation or replacement during
a Qt notification cannot publish an old request or erase a replacement. Qt
guarded pointers cover observers that immediately destroy the controller.
Five actual Qt callback tests cover destruction, reentrant cancellation and
replacement, without PAM, credentials or installed-service changes.

Frozen `1a638ef1` was rebuilt from a full, checksummed Git-blob archive in a
fresh dev-vm tree; all 29 configured suites passed. These later overlay and
settings corrections are a subsequent checkpoint, not part of that archive.


### Original request fill and configuration sources

Configuration directory discovery and ordering now run in Rust with Qt retaining
locale collation/path conversion and KConfig parsing. A real Qt differential
fixture compares case, numeric and Unicode names, non-extension files, hidden
entries, directories, symlinks and broken symlinks against the original QDir
selection. Source precedence and one-time singleton construction remain intact.

The original one-password or username/password prompt policy is now Rust-owned
and bound to the original request generation. Actual QObject fixtures replace or
destroy a request while its first response callback is running; no response or
completion reaches the replacement request. Normal layouts and unsupported
multi-prompt layouts retain their previous behavior. Local desktop launch
environment selection is also Rust-owned; exact environment comparisons cover
empty/multiple desktop names and absent/present VT numbers. This does not change
original desktop discovery, PAM policy, wallet behavior or VT ownership.

The complete private dev-vm build and all 31 configured suites pass. Both ongoing
output-loss runs are separate frozen images; neither uses this later batch.


### Bounded seat refresh and original terminal selection

A private D-Bus stress fixture reproduced 1,001 simultaneously retained property
watchers after 1,000 invalidations while the first reply was withheld. Rust now
permits one original read and one coalesced refresh. New complete property
notifications supersede the queued refresh; stale/replaced replies still cannot
alter the current seat. The same 2,000-event regression now passes with at most
one pending watcher, alongside generation replacement and destruction tests.
This is daemon-side bounded retention, not evidence of Harry's greeter source.

Terminal selection now uses Rust's stock sd-login adapter and the existing Rust
VT implementation. Initial/current/new-VT preference is preserved. Missing TTY
metadata is distinct from a failed read; incomplete enumeration, stale sessions
or unreadable state cannot declare an existing terminal free. The original
closing-session filter remains. This observational allocation path is separate
from original-desktop reuse validation and grants no new unlock/protection
authority. The API ownership/absence rules follow systemd's
[session list](https://www.freedesktop.org/software/systemd/man/latest/sd_get_sessions.html)
and [session metadata](https://www.freedesktop.org/software/systemd/man/latest/sd_session_get_state.html)
documentation. Read-only live probes perform no VT open, activation or login.

The full private build and all 31 CTest suites pass, including 132 active Rust
core tests. The standalone observation binary also passes its read-only/unknown
state/allocation-policy fixtures. An omitted private Wayland-data build prefix
and a Rust callback type error were corrected before the successful build.
The original reuse policy, translated QML, package service settings and wallet
behavior remain unchanged. No installed service was changed.

### Original keyboard profile and overlay actions

An actual Qt callback test reproduced an old locale reply marking a replacement
user selection resolved. Rust now pins preparation to the original selection;
Qt guards reentrant destruction and rechecks that selection after notifications,
blocking locale reads and configuration IO. A replacement remains pending and
cannot receive old language/date readiness. Shortcut selection, the exact local
KWin layout payload and overlay action plans are now Rust-owned. Qt retains
atomic QSaveFile replacement, native notifications, timers and protocol effects.
Existing defaults, candidate order, original base commit and UTF-8 replacement
semantics remain covered.

All eight standalone keyboard suites and all 31 full-build suites pass on dev-vm.
The full run includes 135 active Rust core tests and the actual private-Wayland
repeat/Alt-hold/compose tests. These are isolated observations, not physical
keyboard/touchscreen acceptance or proof that all greeter growth is fixed.

### Original helper failure continuation and daemon socket ownership

A real Qt failed-start observer that immediately starts a new dummy helper
reproduced a 75-second fixture stall and loss of the replacement run. Failed
startup notification is now delivered after Qt's original bookkeeping returns;
Rust generation checks prevent old diagnostic/exit/stop continuations from
retiring a new run. The original queued diagnostic versus authentication rules
remain intact. The focused real-child/socket suite and 135 Rust core tests pass;
no PAM or desktop code executes in this fixture.

The fixed greeter socket's account lookup/ownership operation and bounded TTY
failure count now live in Rust. Ownership is applied through an original retained
socket descriptor; replacement regular files and symlinks are refused. A missing
service account or ownership failure does not continue with an unusable greeter
socket. Existing listening sockets remain reusable for greeter restart. Ordinary
same-user kernel fixtures check retained identity and replacement refusal.

The complete long-press trigger decision and threshold state now live in Rust,
using the unchanged original Alt-hold modifier policy. Qt retains event/Unicode
conversion and timer delivery. Plain repeat, unsupported modifiers, deletion keys,
no-candidate cases, cancel and one-shot timer expiry retain their original rules.

The combined full private build and all 31 configured suites pass, including 138
active Rust core tests. The initial strict build refused a newly deprecated Rust
atomic convenience API; a portable checked compare/exchange loop replaced it.
No installed application or service was changed.

### Keyboard settings and greeter event policy

Keyboard settings values, defaults, locale ordering, dirty revisions and immutable
save snapshots now live in Rust. KDE retains native config serialization and QML
property notifications. A completed save cannot clear an edit made during that
save, and a failed save remains dirty. The previous keyboard KCM's separate
`m_saveNeeded` value was never updated. The actual KCM fixture now verifies all
six settings, Hebrew/Japanese locale ordering, save/reload and a reentrant edit
through the real KConfig singleton in an isolated configuration directory.

Keyboard layout discovery also uses Rust while retaining KDE's standard-path
order and the existing Qt-layout override. Greeter input classification and the
literal-only mock login rule moved to Rust. Native QObject guards cover event
observers that destroy the filter immediately; submitted mock passwords are no
longer written to its debug log. This does not change real authentication.

The complete dev-vm build and all 33 configured CTest suites pass, including the
new real KCM and event-filter fixtures. The Rust core has 144 active tests and two
explicit root-only tests excluded from the ordinary run. Physical input feel and
an installed real login with the fully migrated helper remain pending.


### Original seat actions

The existing greeter account/service/seat selection, fallback TTY eligibility
and ordered unlock/activate policy now run in Rust. Qt retains generated logind
calls and checks the original authenticated attempt before and after each call.
A cancellation during unlock cannot continue into activation. Greeter switching
also retains its original seat object across blocking discovery rather than
using a replacement seat. Original-desktop inventory/pins and post-authentication
revalidation are unchanged; this grants no new session-association authority.

The complete private build and all 33 suites pass, including 146 active Rust core
tests. Injected action failures and retirement at each boundary preserve ordering
and prevent later calls. These action tests are isolated; they do not constitute
a physical unlock, activation or RDP trial.
