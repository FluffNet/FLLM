# Wallpaper lifetime and memory validation

The wallpaper executable is `plasma-login-wallpaper`, built from
`src/frontend/wallpaper`. Its user unit is `plasma-wallpaper.service`.

The measurements below describe the original wallpaper ownership fix. The
[current memory policy and greeter audit](MEMORY-DIAGNOSTICS.md) cover the
subsequent per-service limits, restart handling and protected notification.

## Fixed

The wallpaper plugin root returned by `QQmlComponent::createWithInitialProperties`
previously had only a visual parent. That did not transfer QObject ownership.
Its configuration loader and property map were also parented to the application,
so output removal retained all three objects until process exit. The plugin now
has a QObject parent in its window, and both configuration objects belong to
that window. A failed non-item component is deleted as well.

This follows Qt's separate [visual and QObject ownership rules](https://doc.qt.io/qt-6/objecttrees.html)
and the [component caller's ownership responsibility](https://doc.qt.io/qt-6/qqmlcomponent.html).
The change is limited to the existing Qt integration glue.

The wallpaper unit also sets `MALLOC_ARENA_MAX=2`. On the tested glibc/Mesa
software-rendering path, repeated window destruction left substantial resident
allocator memory despite live heap allocations settling. Limiting this process's
arenas substantially reduced that retention. It does not cap live allocations,
change another service's allocator, or fix unowned/shared graphics allocations.
There is no new dependency, restart policy, periodic trimming or hard memory kill.
The tradeoff is potentially more allocator contention in highly threaded plugins.
See the [glibc allocator documentation](https://sourceware.org/glibc/manual/latest/html_node/Memory-Allocation-Tunables.html).

## Validation

Tests ran on a development VM using stock KWin 6.8.3, Plasma 6.8.3, Qt 6.12.0,
Mesa 26.2.7 and glibc 2.44, with 16 virtual CPUs. Virtual KWin tests used
1920x1080 outputs and Mesa software rendering (two outputs for removal/scale
tests, one for idle/blur). Each stress scope had a 1.5 GiB
memory limit and a runtime limit; installed login services were not replaced.

- The permanent 30-cycle object-lifetime regression fails against the original
  source and passes against the fix. The original retains 30 plugin roots and
  30 configuration pairs; the fix retains none. This fixture uses synthetic
  screen events on a private X display, not hardware output events.
- Real Wayland output disable/enable instrumentation confirms that the corrected
  window and plugin root are destroyed. This did **not** by itself fix the
  separate renderer/allocator RSS growth.
- With the ownership fix but default allocator, nine actual output disable/enable
  cycles grew anonymous RSS from about 227 MiB to 944 MiB. Repeated scale-only
  changes settled around 316 MiB instead of continuing that growth.
- A Valgrind Massif run of five output cycles showed recurring settled live heap
  measurements around 255-266 MiB, rather than the same rising RSS pattern.
  Major allocations were Mesa/Qt rendering resources. Profiler overhead means
  its RSS is not directly comparable with an unprofiled run.
- The Qt software scene-graph control settled around 51 MiB anonymous RSS.
  This renderer omits shader effects, so it is a control, not a product change.
- With `MALLOC_ARENA_MAX=2` alone, 51 disable/enable cycles completed; anonymous
  RSS ended around 358 MiB, with no swap. This is a mitigation for observed
  retention, not a proof that all output/driver leaks are eliminated.
- A ten-minute original-binary idle control warmed up to about 197 MiB anonymous
  RSS and then remained flat for the last seven minutes. Its mapped shared RSS
  remained about 24 MiB. This is not an overnight or Intel-driver validation.
- The generated wallpaper unit passes `systemd-analyze --user verify`.
- The Rust accounting tool builds with warnings denied and passes three unit
  tests. A Linux fixture verifies a fully populated but unmapped 16 MiB memfd
  through two descriptor aliases, one surviving alias and final closure.

The loop records state before each cycle and performs one final cycle after its
last numbered sample. Counts above include that final cycle where applicable.
Private raw machine records are not included in this repository.

## Remaining boundaries

A process's RSS, global Shmem, cgroup charge and graphics-object size are
intersecting views of memory. An OOM victim or the process invoking the OOM
killer does not establish who owns growing shared memory. The standalone
[private accounting tool](../tools/diagnostics/README.md) captures the missing
cross-UID process, descriptor, mapping, cgroup and graphics views for a future
reproduction. Missing driver counters remain unavailable, not zero.

The wallpaper has no FLLM-specific inactive-session hook; visibility and frame
scheduling depend on Qt/Wayland/KWin. A live shader source does not by itself
prove continuous allocation. Hardware DPMS, an actual Intel graphics workload,
animated/third-party wallpapers and overnight behavior remain separate tests.

At the time of these original measurements, the wallpaper unit had no restart policy. The greeter target wants the
wallpaper but binds to the greeter and KWin services. Loss of those critical
services can stop the target. The launcher waits in its event loop after startup
and does not monitor target failure. This is a separate recovery limitation;
these memory changes do not add an OOM restart loop or attempt to take the
console from an existing desktop.

Additional completed checks:

- Sixty alternating blur/unblur calls followed by five minutes idle passed with
  the final binary and two-arena setting. Anonymous RSS settled around 218 MiB;
  mapped shared RSS stayed around 16 MiB. This checks the real shader path under
  virtual KWin, not physical keyboard/touch feel.
- Five isolated wallpaper SIGKILL/relaunch cycles returned the test cgroup to
  approximately 321-322 MiB after each kill, including its still-live compositor
  and bus. Its remaining shared charge stayed around 40 MiB rather than growing
  each cycle. This is not proof that all graphics allocations were released or
  a test of production greeter auto-recovery under system-wide OOM.
- Three real RDP connections to the development VM reached authenticated desktop
  capture and were cut by killing only their test clients. The original desktop
  session and leader survived. The installed, unmodified greeter wallpaper's
  anonymous RSS stayed at about 305 MiB during these connections. These tests
  exercise the installed baseline, not installation of this wallpaper candidate.

The RDP accounting series completed 50 samples over 12 minutes 44 seconds,
including 10 minutes 49 seconds after the last client cut. All original desktop,
broker and greeter process generations remained unchanged. Greeter wallpaper
anonymous RSS was unchanged throughout; global Shmem stayed around 181 MiB in
the final five minutes after the isolated render tests had ended. The test used
a static desktop, disabled audio and loopback RDP on the VM, not an overnight
hardware/video workload. No runaway growth was reproduced in this short run.
