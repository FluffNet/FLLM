# Bounded output-lifetime diagnostics

Greeter and wallpaper emit `FLLM_MEMORY v=1` records to their service journals.
These observations never change ownership, request a collection, trim memory,
restart a service or affect authentication. Rust implements collection, numeric
parsing, rate limits and formatting; the Qt bridge only observes object lifetime
and supplies output events.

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

## Opt-in memory measurements

Set `FLLM_MEMORY_DIAGNOSTICS=1` in **both** `plasma-login.service` and
`plasma-wallpaper.service` environments for a coordinated diagnostic session.
This requires their next startup; do not restart an active login screen merely
to enable collection. Remove the diagnostic override when the capture is done.
The variable is checked once per process. Ordinary records say `detail=false`;
without opt-in there are no `/proc` reads or allocator queries.

Opt-in records add process RSS, anonymous/file/shared RSS in KiB and glibc
`mallinfo2` used/free/arena/mmap totals in bytes. `/proc/self/status` reading is
capped at 16 KiB. Missing/invalid fields are `unknown`, not zero. Unsupported
allocator platforms report unavailable. Free arena space is not necessarily
resident; do not add it to RSS. These process measurements are not cgroup
charges, and shared mappings may be counted in multiple processes.

No credentials, usernames, prompt text, keystrokes, clipboard, mapping contents,
raw Wayland traffic, pathnames or monitor serials are collected. Diagnostic
records contain fixed labels and numeric fields. No mapping dumps or graphics
FD contents are collected in this initial implementation.

## Reading a recurrence

Compare created/removing/retired records for the same process and output ID.
For a sole output, retired windows/roots/plugins should reach zero after
normal synchronous teardown. Deferred cleanup may need the later observation.
A rising live-root count indicates an ownership problem. Flat root counts with
rising used heap suggest another allocation path; growing free arenas suggest
allocator retention. Rising shared RSS needs separate buffer/mapping attribution
and is not automatically a graphics leak. Preserve the surrounding journal to
correlate with kernel connector and compositor events. The diagnostics cannot
identify all KWin/driver references or establish the HDMI loop's initiator.

## Validation

Five Rust tests pass on macOS and Linux: initial/rate limits, the lifetime cap,
independent initial power-request allowance, quiet timer behavior and strict
numeric parsing. Both application builds and the wallpaper regression target
pass on Linux. An isolated 20-cycle virtual-KWin run with detailed capture
completed without a safety stop; sampled retired windows/roots/plugin roots
returned to zero, and the burst stayed at 16 records per application.
Default-mode greeter activation/selection/queued teardown passed and emitted no
memory fields. Both applications passed normal exit with detail enabled.
The final two-output wallpaper regression passed 30 cycles, preserved the other
output's root/configuration and exited normally. Timing/rate-limit policy is
unit-tested with simulated timestamps; no real DPMS request was issued by these
tests. Working installations and physical displays were not changed.
