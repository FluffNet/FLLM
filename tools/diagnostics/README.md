# Private memory accounting

`memory-snapshot.rs` is a standalone, read-only Linux diagnostic. It is not
installed, run by the greeter, or uploaded automatically. Build with system Rust:

```sh
rustc --edition=2021 -D warnings -O tools/diagnostics/memory-snapshot.rs -o /tmp/fllm-memory-snapshot
rustc --edition=2021 -D warnings --test tools/diagnostics/memory-snapshot.rs -o /tmp/fllm-memory-tests
/tmp/fllm-memory-tests
```

Run as root to inspect the separate greeter, desktop, compositor and broker UIDs.
Use a new directory beneath a trusted, root-owned parent. The tool creates its
output directory with mode 0700 and files with mode 0600; it refuses an existing
output directory. It does not harden an untrusted parent directory.

```sh
sudo /tmp/fllm-memory-snapshot /var/tmp/fllm-memory-before
# A bounded 30-minute series; collection time is additional to each interval.
sudo /tmp/fllm-memory-snapshot /var/tmp/fllm-memory-series 30 60
```

For an overnight reproduction, `60 480` requests eight hours plus collection
time. Confirm disk space first: this produces hundreds of private snapshots.
Stop with Ctrl+C when sufficient evidence has been collected. There is no
background daemon or automatic recovery/restart action.

Capture before connection, after each output/login/RDP transition, while idle
and after disconnect. Record the transition time separately. Preserve the boot
ID: a post-reboot sample cannot explain allocations from the previous boot.
Do not deliberately exhaust a working computer to obtain evidence.

## What is captured

- System memory, swap, pressure and VM counters.
- Per-process generation, UID, RSS, anonymous/file/shared PSS, swap and cgroup.
- Relevant memfd, tmpfs, DMA-BUF and DRM descriptor identities and accounting.
- Shared mapping counters, without mapped contents or pathname text.
- Hierarchical cgroup memory/swap/events, including empty surviving cgroups.
- Available DRM/DMA-BUF and i915 aggregate counters, without mounting debugfs.

No command lines, environments, credentials or process-memory contents are read.
The files still contain private machine identifiers and must be reviewed and
redacted before publication. Permission failures and bounded-read/traversal
limits are recorded in `errors.txt`; unavailable does not mean zero.

## Interpretation

These are different views of overlapping memory, not numbers to add together.

- RSS can count a shared page in multiple processes. PSS apportions mappings,
  but neither identifies all unmapped, descriptor-held or kernel-held storage.
- Match PID **and** start ticks. Discard FD/mapping rows when the final generation
  check reports loss or replacement. A sample is not an atomic system snapshot;
  descriptors and memberships can change while being read.
- Deduplicate descriptor aliases by device/inode. Logical size and allocated
  blocks are not resident RAM or exclusive ownership. Closing one alias does
  not release an object retained elsewhere.
- Deduplicate DRM clients by device and `drm-client-id` before interpreting
  driver counters. Shared buffers can occur in several clients. Driver totals
  and resident/shared counters have different meanings and availability.
- Cgroup parent counters include descendants. Do not sum a parent and its
  children. Process exit does not guarantee every charged shared object is gone.
- Global `Shmem` includes more than the resident shared mappings listed in an
  OOM task table. A growing gap needs FD, cgroup and graphics evidence, not an
  attribution based on which process invoked the OOM killer.

Kernel references: [DRM client accounting](https://docs.kernel.org/gpu/drm-usage-stats.html)
and [cgroup v2 memory accounting](https://docs.kernel.org/admin-guide/cgroup-v2.html).
