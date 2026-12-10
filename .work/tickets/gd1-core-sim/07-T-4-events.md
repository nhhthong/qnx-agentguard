# T-4: Event ring and EVENTS over TCP

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R2.4, R10.1, R10.2
**Blocked by:** T-9
**Status:** ready
**Tracker:** #6
**New infrastructure:** none
**Files:** target/core/events.h, target/core/events.c, target/core/agentd_core.c, target/core/proto_line.c, target/sim/agsim.c, target/tests/test_core.c, host/tests/test_sim.py, Makefile
**Proof:** `make test`: unit tests for a 128-entry ring (overflow drops oldest, newest n oldest-first) and EVENTS range errors; test_sim sends `ESTOP test_reason` then `EVENTS 5` and sees `start` then `estop` with detail `test_reason`
**Step:**
**Base:**
**Baseline:**

**What to build:** An operator asks `EVENTS [n]` and gets the newest n security and control events (`ms`, `kind`, `detail`), oldest first, from a thread-safe 128-entry ring that agentd and agsim share.

- [ ] Ring of 128 entries; overflow drops the oldest; `EVENTS n` with n in 1…100, default 20
- [ ] `start` and `estop` events recorded by the core; out-of-range n is an `ok:false` error
- [ ] Unit and end-to-end tests as in Proof

## Test plan (added by /dev:implement-ticket)

## Result
