# T-9: Vehicle commands over TCP: DRIVE, ESTOP, SCENARIO, RESET, CHAT stub

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R2.4, R3.3, R4.3, R7.1, R10.1, R10.2
**Blocked by:** T-5
**Status:** ready
**Tracker:** #13
**New infrastructure:** none
**Files:** target/core/proto_line.c, target/core/agentd_core.c, target/sim/agsim.c, target/tests/test_core.c, host/tests/test_sim.py
**Proof:** `make test` passes: `DRIVE 99 50` returns `applied_speed_mps` 15, `applied_steer_deg` 30, `clamped` 1, `served_prio` 10; AEB stops before an obstacle; ESTOP latched; RESET refused while moving, accepted at standstill; CHAT answers "agent unavailable"
**Step:**
**Base:**
**Baseline:**

**What to build:** An operator drives the simulated car over TCP: DRIVE, ESTOP, SCENARIO and RESET reach the controller and reply as the spec says, and CHAT (serialized by its own mutex) answers "agent unavailable" until gd2 plugs in the agent.

- [ ] Every valid and invalid form unit-tested: missing argument, bad number, bad reason `^[a-z_]{1,31}$`, SCENARIO 0…1000, empty CHAT
- [ ] RESET while moving is `ok:false` with an error derived from the controller refusal, no hard-coded errno
- [ ] End-to-end tests as in Proof

## Test plan (added by /dev:implement-ticket)

## Result
