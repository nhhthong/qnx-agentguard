# T-2: Latency histogram and the controller with PI mutex

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R3.4, R10.1
**Blocked by:** T-1
**Status:** done
**Tracker:** #4
**New infrastructure:** none
**Files:** target/core/latency.h, target/core/latency.c, target/core/controller.h, target/core/controller.c, target/tests/test_core.c, Makefile
**Proof:** `make test-host` prints latency and controller tests passing (percentiles, misses > 2000 µs, max, reset; telemetry snapshot with p50/p99/max/misses)
**Step:** close
**Base:** ea44b15
**Baseline:** green (`make test`: 48 checks, 0 failures)

**What to build:** The control loop's timing is measurable in portable C: each tick's lateness goes into a 10 µs histogram up to 20 ms plus overflow, giving p50, p99, max and deadline misses. The controller wraps vehicle + latency behind a `PTHREAD_PRIO_INHERIT` mutex and produces a full `ag_telem_t` snapshot, so both the QNX `safety_ctrl` and the Linux simulator can share it.

- [x] Histogram: 10 µs buckets to 20 ms + overflow; p50, p99, max, misses; reset
- [x] Controller API: tick, drive, estop, scenario, reset, telemetry snapshot; state guarded by a PI mutex, lock held briefly
- [x] Tests cover percentiles, misses, max, reset, and a telemetry snapshot after a scripted drive

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: no, a wrong percentile or miss count would silently corrupt the bench evidence M1–M4; Undone by revert: yes; Contained: yes, new modules, no callers: `grep -rn "latency_\|controller_" target` empty at Base)
Seams:
- `latency_reset/add/percentile/summary` in `target/core/latency.h`
- `controller_init/destroy/tick/drive/estop/scenario/reset/telem` in `target/core/controller.h`
Baseline: `make test` green at Base (48 checks, 0 failures)

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| p50/p99 over samples 1..100 µs | unit | `test_latency_percentiles` → p50 60, p99 100, max 100 | worked example by hand from the bucket rule below |
| a sample exactly at a bucket's top is reported exactly (capped by max) | unit | `test_latency_small` → five samples of 5 µs give p50 5 | worked example |
| miss means > 2000 µs; overflow ≥ 20 ms reports max | unit | `test_latency_misses` → 2000 not a miss, 2001 and 25000 are; misses 2; p99 25000 | SPEC "Hằng số": deadline miss > 2000 µs; histogram to 20 ms + overflow |
| reset clears everything | unit | `test_latency_reset` | SPEC "Đo trễ" |
| exit summary format | unit | `test_latency_summary` → `ticks=3 p50_us=… p99_us=… max_us=… misses=…` | SPEC "Đo trễ": `ticks= p50_us= p99_us= max_us= misses=` |
| controller drive returns clamped values and the caller's priority | unit | `test_controller_drive` → applied 15, clamped 1, served_prio 10 | SPEC `ag_drive_t`, envelope |
| telemetry snapshot fills every field after a scripted drive | unit | `test_controller_telem` → v 7.5 after 3 s, ticks 300, p50 5, served_prio 10, control_prio 80, clamp_count 1, state LIMITED, last_cmd_age_ms ≤ 200 | SPEC `ag_telem_t`, accel 2.5 m/s² |
| last_cmd_age_ms when never commanded | unit | `test_controller_telem` → UINT32_MAX | decision below |
| commands and ticks from two threads under the PI mutex | integration (smoke, ASan) | `test_controller_threads` → 20000 ticks counted, no sanitizer report | SPEC "Resource manager": shared state under a PRIO_INHERIT mutex |

Bucket rule (decision, ASK below): bucket i holds [10·i, 10·i+10) µs; a percentile is the smallest bucket whose cumulative count reaches ceil(p·n), reported as the bucket's upper edge capped at the max sample; the overflow bucket reports the max.

Not applicable:
- performance: no number for host code; latency of the real loop is M1–M4 on QNX

## Result

Goal: tick timing is measurable and the vehicle is shared safely between threads. Added `target/core/latency.{h,c}` (10 µs buckets to 20 ms + overflow, p50/p99/max, misses > 2000 µs, summary line) and `target/core/controller.{h,c}` (vehicle + latency behind a `PTHREAD_PRIO_INHERIT` mutex, full `ag_telem_t` snapshot, caller's `served_prio`), 8 new tests.

Proof: `make test` → `79 checks, 0 failures` (ASan+UBSan); TSan build of the suite → no warnings; `make qnx-check` ok. Tests were written first and seen red (build failed: no `latency.c`). Verdict: VERIFIED.

Decisions:
- ASK: percentile semantics (spec silent)? -> bucket upper edge capped at the max sample; overflow reports max (see Test plan).
- ASK: `last_cmd_age_ms` when never commanded? -> UINT32_MAX.
Review (`/review-code`: Standards, Spec on sonnet; Adversary inputs on opus, timing on sonnet; Impact checked inline: new modules, nothing reads them, Makefile `CORE_SRC` only):
- Fixed (Spec + timing adversary): percentile scans moved out of the lock; `controller_telem` copies the histogram under the lock (`_Thread_local`) and computes after unlocking.
- Noted (inputs adversary, reproduced): `hist[]`/`misses` are uint32 and wrap after 2^32 ticks (≈ 497 days at 100 Hz); bench runs are 60 s.
- Dismissed: p = NaN (callers pass 0.50/0.99 only); duplicated lock/unlock in command wrappers and command-age check (nits); include order.
- Not verified here: PRIO_INHERIT behaviour on QNX (protocol set, error returned).
verify on QNX: `pthread_mutexattr_setprotocol(PTHREAD_PRIO_INHERIT)` in `controller_init`.
Applied: test-plan, review-code; skip: test-tdd skill not loaded, tests written first and seen red.
