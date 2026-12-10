# T-10: Keepalive 5 Hz

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R4.4, R2.4, R10.2
**Blocked by:** T-9
**Status:** ready
**Tracker:** #14
**New infrastructure:** none
**Files:** target/core/agentd_core.h, target/core/agentd_core.c, target/sim/agsim.c, target/tests/test_core.c, host/tests/test_sim.py
**Proof:** `make test` passes: a unit test with an injected period and a counting fake backend shows resends and stop on ESTOP/RESET; test_sim drives 5 m/s once, waits 2 s, TELEM still shows v ≈ 5 and NORMAL, `keepalive` true
**Step:**
**Base:**
**Baseline:**

**What to build:** After one DRIVE, the car keeps its speed because agentd resends the last applied command every 200 ms; ESTOP and RESET stop the resend, and when agentd dies the watchdog stops the car.

- [ ] Last applied DRIVE from any source is stored and resent every 200 ms (period a parameter for tests)
- [ ] ESTOP and RESET stop keepalive; TELEM reports `keepalive`
- [ ] Tests as in Proof

## Test plan (added by /dev:implement-ticket)

## Result
