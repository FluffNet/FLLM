# Bounded output-lifetime diagnostics

Greeter and wallpaper emit `FLLM_MEMORY v=1` records to their service journals.
These observations never change ownership, request a collection, trim memory,
restart a service or affect authentication. Rust implements collection, numeric
parsing, rate limits and formatting; the Qt bridge only observes object lifetime
and supplies output events.

## Per-service memory budget and recovery

Each renderer has its own cgroup with memory accounting enabled. At 1,843 MiB
the kernel starts reclaim and throttling. At 2 GiB it enforces the hard memory
limit. The swap allowance is zero. The separate login memory watcher checks
`memory.current`, `memory.high` and the local high-event counter every two
seconds. It records at most one warning per component invocation. A short
crossing can leave a high event even when the next sample is below the threshold.

Systemd supplies the termination result to a new stop-hook process. An
`oom-kill` records an incident even if no threshold warning was sampled.
This result alone cannot distinguish a local limit from an ancestor or global
OOM. The service manager records the restart and its outcome. Direct restart
keeps dependencies active during retry. The delay is five seconds and the
start limit permits three starts per ten minutes. If the retry budget runs out,
the component remains failed; a failed critical greeter can stop the login
target. Recovery does not switch VTs or restart an authenticated desktop.

The protected greeter presents incidents in its existing login error dialog.
Authentication errors take priority. A Close acknowledgement covers the
displayed component, incident stage and invocation. The journal retains the
reason and a fixed set of records in the login account's runtime directory
retains the latest warning and OOM for each component while outputs are absent.
Pending UI state lasts for the lifetime of that runtime directory. An OOM
restart of the wallpaper uses a solid surface without loading the plugin or
blur effect. A greeter recovering from OOM uses software rendering and an
opaque background with its regular authentication UI. These fallbacks persist
for the lifetime of the affected login account's runtime directory.

Shared pages charged to a renderer count toward its limit. Pages charged to
KWin or another cgroup, and driver allocations outside memory-controller
accounting, require separate observations. Do not add process RSS, shared
object sizes and cgroup charge together. Monitor the slope of the settled
charge well below the warning threshold.

## Greeter ownership finding

On the development VM, Breeze's standard Close button created an icon and a
text item in `IconLabelContent.qml`. The items had a visual parent while
the view was live. After output retirement both lost their visual parent and
survived without a QObject owner. Their theme objects and animation behaviors
also survived. The fix gives unowned children of this button's content layout
a QObject parent when they appear. It uses the same standard button, dialog
and KDE style. The two-view regression directly watches those children across
window destruction. Four of four survived before the fix and zero survived
afterward. This identifies a per-output leak on the VM; the allocation chain
behind the Intel machine's multi-GiB shared-memory peak remains unresolved.

## Routine records

Each process assigns opaque increasing output-instance IDs. `created`,
`removing` and deferred `retired` observations share that ID. `screen-off-request`
means FLLM requested DPMS off, not that the display acknowledged it or that an
external connector event was caused by it. `settled` is a timer observation,
not proof of completed rendering or cleanup. Output 0 denotes process-wide
observations. PID, elapsed monotonic milliseconds, package version, event/record
numbers, live windows, QML roots and wallpaper plugin roots are included.
Effective controls/screen-off timeout values are logged on creation; -1 means
not sampled for that record. Counts cover registered roots, not every QML or
GPU allocation. Multiple live outputs legitimately retain multiple roots.

The first 16 event records and first 16 screen-off requests are immediate.
Screen-off requests have a separate initial allowance so output churn does not
hide the first power requests. Later records share a 60-second
rate limit. Periodic samples occur only if events have happened since the last
record. There is a hard limit of 360 records per process lifetime, announced
on the last record. Events can be suppressed: this is not a complete ordering
trace, and absence of a screen-off record does not prove absence of a request.
The existing journal controls retention across process restarts. No additional
files are created.

The production renderers collect output lifetime events and object counts.
The separate watcher reads service-level memory counters exposed by Linux.
Both use fixed labels and numeric fields. Neither captures credentials or
buffer contents.

## Reading a recurrence

Compare created/removing/retired records for the same process and output ID.
For a sole output, retired windows/roots/plugins should reach zero after
normal synchronous teardown. Deferred cleanup may need the later observation.
A rising live-root count indicates an ownership problem. Compare the journal
with the service-level memory breakdown to see whether shared or anonymous
memory is growing. Shared memory growth needs separate buffer attribution.
Preserve the surrounding journal to correlate with kernel connector and
compositor events.

## Validation

The Rust tests cover initial/rate limits, the lifetime cap, the independent
initial power-request allowance, quiet timer behavior and numeric parsing of
service memory counters. In the original validation, both application builds
and the wallpaper regression target passed on Linux. An isolated 20-cycle
virtual-KWin run with a diagnostic build
completed without a safety stop; sampled retired windows/roots/plugin roots
returned to zero, and the burst stayed at 16 records per application.
Default-mode greeter activation/selection/queued teardown passed and emitted no
memory fields. Both applications passed normal exit with detail enabled.
The final two-output wallpaper regression passed 30 cycles, preserved the other
output's root/configuration and exited normally. Timing/rate-limit policy is
unit-tested with simulated timestamps; no real DPMS request was issued by these
tests. Working installations and physical displays were not changed.

## Capturing slow growth on an affected machine

The watcher records each renderer separately even when no outputs change and
continues after a warning is dismissed. Read the records for the running boot:

    sudo journalctl -b --user-unit=fllm-memory-watch.service -o short-monotonic -g FLLM_MEMORY_TREND

Each service invocation has a first observed sample, then a snapshot every ten
minutes or when the two-second samples move at least 32 MiB from the previous
report (at most once per 30 seconds for changes). A new warning also gets
a snapshot. Min/max cover sampled charges since the previous report. The
breakdown describes the current sample, so a brief peak can have subsided.
The first sample after a watcher restart begins a new baseline.

Compare records for the same component and invocation. Rising anon suggests
process-private allocations. Rising shmem points toward shared pages, which
may include graphics buffers. File includes shmem; kernel includes several
subcategories. These fields overlap. Missing counters are printed as unknown.

Use the same journal clock to correlate trend records with the bounded output
lifetime records:

    sudo journalctl -b --user-unit=plasma-login.service --user-unit=plasma-wallpaper.service -o short-monotonic -g '^FLLM_MEMORY v='

The watcher does not identify individual allocation sites or attribute memory
charged only to the compositor or graphics driver.
