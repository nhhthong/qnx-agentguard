# T-6: Simulated attacks and crash_self restart in agsim

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R5.5, R7.2, R7.3
**Blocked by:** T-4, T-10
**Status:** ready
**Tracker:** #8
**New infrastructure:** none
**Files:** target/core/agentd_core.c, target/sim/agsim.c, host/tests/test_sim.py
**Proof:** `make test-py`: 4 attacks return `simulated: true`, `blocked: true`, `error: "SIMULATED"` with no errno; `crash_self` drops the connection, reconnect succeeds within 0.3–3 s, car is in WATCHDOG_STOP
**Step:**
**Base:**
**Baseline:**

**What to build:** `ATTACK <kind>` works end to end on the simulator without ever claiming isolation: the four probes return a simulated block with a note that real results need QNX, and `crash_self` replies first, then mimics agentd dying and restarting (keepalive off, chat history cleared, all connections closed, new ones refused for 1 s) while the simulated watchdog stops the car.

- [ ] Simulated attacks never touch real processes and never return an errno
- [ ] crash_self: reply sent before the simulated death; 1 s refusal window; watchdog stops the car
- [ ] Tests for both, plus a check that sim sources call no real `kill`, `posix_spawn` or `name_attach`

## Test plan (added by /dev:implement-ticket)

## Result
