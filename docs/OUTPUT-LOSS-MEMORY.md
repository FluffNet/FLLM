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

## Historical interim long-test observations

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

## Follow-up: remaining greeter growth

A later interim long-run checkpoint reached 500 baseline stress cycles, 383
corrected stress cycles and 407 stable-control periods. All remained running.
The corrected greeter charged 324.7 MiB, wallpaper 320.5 MiB and KWin 184.8 MiB.
Consecutive 50-cycle greeter averages increased from 321.3 to 323.6 MiB; the
stable control averages were 260.23 and 260.25 MiB. Slow stress-related growth
therefore remains unresolved. Neither a completed endurance pass nor a plateau
is claimed.

Additional private tests used the current `0e6c7052` application images:

- 100 accelerated dev-vm output cycles plus 60 seconds settling completed
  without the safety stop. Greeter settled around 301.4 MiB, with settling
  samples between 301.4 and 302.9 MiB.
- Another 100 cycles plus 90 seconds settling instrumented the QML engine.
  Its child count stayed around 46-47. One diagnostic-only garbage collection
  reclaimed approximately 0.4 MiB, insufficient to explain the observed charge.
  No forced collection was added to production. Engine-child counts do not
  enumerate every JavaScript object or native allocation.
- A separate 40-cycle software-rendered Valgrind Massif run completed without
  a safety stop. Saved allocation snapshots show some increasing SVG/icon
  rasterization allocations through Qt, KIconLoader and Kirigami. This is a
  profiling lead, not proof those allocations are leaked or unbounded. It does
  not justify removing icons or changing cache policy. Unresolved frames and
  differences between software rendering and the long GL run limit attribution.
- Private shy-pc runs completed 60 cycles plus 60 seconds settling and 30 cycles
  plus 30 seconds settling. Greeter charges settled at 103.1 and 98.4 MiB;
  wallpaper at 82.4 and 69.7 MiB. The first greeter settling sequence decreased
  from 104.7 to 103.1 MiB. These short runs did not reproduce runaway growth.
- A further four-cycle probe directly identified the greeter's OpenGL renderer
  as AMD Radeon RX 7800 XT/radeonsi. The test uses stock KWin's virtual backend
  and synthetic output changes, not physical HDMI disconnect or DPMS. It is
  real AMD rendering evidence, not Harry's Intel/i915 reproduction.

All three shy-pc test units ended successfully. The existing desktop compositor
kept its original process and start time. No installed binaries, display-manager
services, physical outputs, authentication or wallet configuration were changed.
Fixture clients are terminated by their bounded harness after measurements;
this is not a replacement for the separately completed normal-exit regressions.

The older app-child counter omitted the separately owned QML engine and must
not be treated as comprehensive object evidence. The deeper probe corrects that
measurement limitation. Test instances share the account's KDE cache locations,
so shared-cache charging is another limitation of strict cross-run comparisons.
No additional production fix was made in this follow-up: no new FLLM ownership
defect was established. Existing functional behavior remains unchanged while
the remaining slow-growth and hardware-specific questions stay open.


## Completed original endurance runs

The corrected output-loss run and stable-display control both completed all
1,000 eleven-second periods and their final ten-minute settling period, without
a safety stop. These are the pre-migration images identified above, not the
final Rust candidate. Component cgroups include more than process RSS.

| Run | Greeter final / peak MiB | Wallpaper final / peak MiB | Compositor final / peak MiB |
| --- | --- | --- | --- |
| Corrected output-loss | 345.2 / 346.2 | 329.0 / 337.0 | 189.1 / 190.1 |
| Stable output | 261.8 / 262.5 | 253.4 / 254.1 | 181.4 / 182.7 |

Each log contains 1,000 cycle samples and 60 settling samples per component.
The output-loss greeter rose from about 328 MiB around cycle 500 to 345 MiB at
the end. The stable control stayed near 261-262 MiB after warmup. This is
remaining slow output-related growth, not proof that its source is fixed.
The separate frozen Rust `c87b4095` 200-cycle run is documented in
`RUST-MIGRATION.md`; it has a different cadence and is not a direct endurance
comparison. None of these fixtures proves the physical HDMI/i915/RDP trigger.
