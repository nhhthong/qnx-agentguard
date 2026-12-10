# T-2: Latency histogram and the controller with PI mutex

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R3.4, R10.1
**Blocked by:** T-1
**Status:** ready
**Tracker:** #4
**New infrastructure:** none
**Files:** target/core/latency.h, target/core/latency.c, target/core/controller.h, target/core/controller.c, target/tests/test_core.c, Makefile
**Proof:** `make test-host` prints latency and controller tests passing (percentiles, misses > 2000 µs, max, reset; telemetry snapshot with p50/p99/max/misses)
**Step:**
**Base:**
**Baseline:**

**What to build:** The control loop's timing is measurable in portable C: each tick's lateness goes into a 10 µs histogram up to 20 ms plus overflow, giving p50, p99, max and deadline misses. The controller wraps vehicle + latency behind a `PTHREAD_PRIO_INHERIT` mutex and produces a full `ag_telem_t` snapshot, so both the QNX `safety_ctrl` and the Linux simulator can share it.

- [ ] Histogram: 10 µs buckets to 20 ms + overflow; p50, p99, max, misses; reset
- [ ] Controller API: tick, drive, estop, scenario, reset, telemetry snapshot; state guarded by a PI mutex, lock held briefly
- [ ] Tests cover percentiles, misses, max, reset, and a telemetry snapshot after a scripted drive

## Test plan (added by /dev:implement-ticket)

## Result
