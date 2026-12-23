---
name: relaycore-profile
description: Measure RelayCore CPU/GPU costs, investigate frame-time regressions or verify an optimization with Tracy.
---

# RelayCore profiling

Use the [profiling procedure](../../../docs/DEVELOPMENT.md#профилирование), current preset, workload arguments and matching Tracy client version. For H-008 use the [current decision](../../../docs/PLAYABLE_SLICE_ROADMAP.md#основная-глава). Historical thresholds apply only to their original reports.

## Establish a baseline before edits

Choose an optimized workload that exercises the reported path. Check what the episode, bench or view actually updates, renders and presents. Stationary views and fixed ticks cannot establish continuous route performance. Debug, ASan and validation FPS do not represent the playable build.

Record revision and local changes, executable/assets, GPU/driver, resolution, VSync, HDR/color path, shadows, audio and validation state. Separate first use from revisits. Record OS/driver cache controls since a new process can reuse caches. Avoid competing builds, GPU tests and captures.

## Attribute and verify

Separate CPU work, GPU intervals, uploads, queries and fence/present waits. Avoid adding nested or overlapping intervals. Missing allocation instrumentation leaves allocations unknown.

Rank costs by contribution and frequency. For diagnosis, report the measured cause or remaining uncertainty. For requested optimization, address demonstrated work or data layout first. For caches verify ownership, invalidation and stale data.

Run affected correctness checks. Compare the same workload and settings, including sample count, frame-time distribution, spikes and capture boundaries. Extend sampling for noise or missing coverage. Keep evidence paths. Claim a speedup only with comparable before/after measurements.
