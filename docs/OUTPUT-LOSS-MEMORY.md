# Output-loss investigation - 2026-11-24

This investigation does not establish that Harry's recurring OOM or reported
13 GiB shared-memory buildup is fixed. Raw journals, machine identities and
diagnostic captures remain private. Working installations were not modified.

## Confirmed fixes

- Previously merged wallpaper ownership fixes tie plugin roots and configuration
  objects to their window (`32044af2`). Keyboard context/proxy and shortcut
  lifetime fixes are recorded in `KEYBOARD-LIFETIME.md` (`bd4f3b09`).
- `dc7c511d` retires a wallpaper by its original output identity even if Qt has
  migrated the window to another output. It also replaces delayed greeter QML
  activation with a guarded named method that checks the current selection.
- The greeter now removes expired guarded pointers from its window registry.
  This fixes small registry growth, not a demonstrated GiB-scale leak.
- The greeter service now matches the wallpaper's `MALLOC_ARENA_MAX=2` policy.
  This reduces allocator retention during repeated render-thread recreation;
  it neither caps live memory nor fixes compositor/driver buffer ownership.
- Wallpaper views are explicitly destroyed before application rendering state
  and the shared QML engine disappear. A two-output test reproduced a normal
  exit SIGSEGV after 30 output cycles: late QObject child deletion reached
  QQuickShaderEffectSource/QQuickWindow rendering code. The corrected destruction
  order preserves the unrelated output and exits normally.

## Eleven-second loop

The supplied journal contains 829 recreation intervals with median 11.021635 s.
The median placeholder-to-recreated-view gap is 0.594879 s. A slow half-cycle
fixture alone therefore does not reproduce the observed timing.

At the first captured transition, PowerDevil records a DRM connector change
with HOTPLUG=1 at 20:40:13.372059. The keyboard reports a placeholder roughly
16 ms later and the greeter roughly 55 ms later. Another connector event at
20:40:13.897623 precedes greeter recreation by roughly 68 ms. This places a
kernel connector notification before the observed Qt teardown, but does not
identify who initiated the change or prove the repeating loop's root cause.

No fixed 11-second FLLM timer was found. The inspected defaults are 30 seconds
for controls and 60 seconds for display sleep; the affected machine's effective
settings remain unknown. Linux DRM's source contains a 10-second polling period
and i915 hotplug fallback polling, but no evidence establishes that this path
was active on the affected kernel. Do not change polling based on this lead.

## Buffer ownership

An isolated stock KWin 6.8.3 virtual-backend copy was instrumented with test-only
weak buffer tracking. Actual greeter and wallpaper clients used Qt Quick GL
through Mesa software rendering and wl_shm. Eight cycles used 600 ms without an
output and 10,400 ms with it.

Each client created 27 buffers, destroyed 24 and retained only its three current
buffers at the final restored output. Every sampled absent-output boundary had
zero client buffers/pools. KWin's corresponding committed GraphicsBuffer
objects also returned from six to zero on every removal, without accumulating
dropped-but-referenced objects. The final live buffers were legitimate current
output buffers; forced fixture shutdown is not evidence of graceful cleanup.

KWin source inspection confirms why both sides matter: destroying wl_buffer
drops the resource, but an outstanding compositor reference can retain the
GraphicsBuffer until its final unref. Client protocol destruction alone would
not prove release. The probe did not take strong buffer references.

This is wl_shm/software-renderer evidence, not Intel DMA/GEM/import ownership
evidence. The VM cannot reproduce the affected i915 hardware path.

## Allocator comparison

The same greeter image was tested with and without the arena limit. With the
default allocator, the safety guard stopped after seven cycles: greeter cgroup
charge was 592.8 MiB, mallinfo2 used space 133.5 MiB and free arena space
715.5 MiB. With two arenas, eight cycles plus 60 seconds settling completed:
greeter charge 262.0 MiB, used space 132.4 MiB and free arena space 78.3 MiB.

Free arena space is reserved allocator space, not necessarily resident memory;
it must not be added to cgroup charge. Similar used space with much lower
retained free space supports the mitigation. It is not a universal memory
ceiling. No periodic trimming, automatic restarts or production memory cap was
introduced. Allocator contention remains a performance tradeoff to monitor.

## Functionality and regression evidence

- Original greeter binary reproduces the delayed null-window exception. The
  corrected real QML passes live activation, selection changes before queued
  execution, and destruction before queued execution. No authentication occurs.
- Forced migration with a second wallpaper retained passes 1,000 fast cycles:
  zero retired roots/windows, exactly one expected configuration pair for the
  surviving output, and normal exit 0. These are synthetic 100 ms cycles.
- Both applications exit normally with live windows on a separate two-output
  stock virtual KWin test. This specifically checks the shutdown fix.
- Production greeter/wallpaper and test probes build successfully; the generated
  greeter unit passes systemd verification. Test probes are not installed.
- Physical input, physical hotplug/sleep, i915 rendering and candidate RDP/login
  were not exercised. No PAM, session-reuse or authentication behavior changed.

## Long tests still pending

At the recorded interim checkpoint, the baseline stress run had completed 348
cycles, the corrected stress run 232, and the stable-output control 255 elapsed
cycle periods. None had completed 1,000 periods or the final ten-minute settle.
The corrected run charged 317.6 MiB to greeter, 320.4 MiB to wallpaper and
183.9 MiB to KWin; its shared memory was approximately 62 MiB combined.
The stable control charged 260.0, 253.5 and 180.9 MiB respectively.

These runs use two arenas, bounded private cgroups and safety stops. The
corrected long-run images are `dc7c511d`, not the later registry/destructor
changes. The stable control predates the QML fix. The baseline combined charge
was 877.5 MiB. These are interim observations, not completed endurance passes
or proof of a plateau. Separate completed tests cover the later changes.

## Remaining joint investigation

Capture effective greeter configuration and installed image versions, then
correlate DRM/udev events, output identities, DPMS/layout requests and process
buffer ownership during actual growth. Inspect remaining FNRDP output/privacy
maintenance after capture stops; a stopped capture pipeline alone does not
prove those paths are inactive. Distinguish live wl_shm, DMA/GEM/imported
buffers, compositor references and allocator retention before attributing the
13 GiB. No integration protocol change is established by these findings.
