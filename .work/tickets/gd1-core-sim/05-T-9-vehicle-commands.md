# T-9: Vehicle commands over TCP: DRIVE, ESTOP, SCENARIO, RESET, CHAT stub

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R2.4, R3.3, R4.3, R7.1, R10.1, R10.2
**Blocked by:** T-5
**Status:** in-progress
**Tracker:** #13
**New infrastructure:** none
**Files:** target/core/proto_line.c, target/core/agentd_core.c, target/sim/agsim.c, target/tests/test_core.c, host/tests/test_sim.py
**Proof:** `make test` passes: `DRIVE 99 50` returns `applied_speed_mps` 15, `applied_steer_deg` 30, `clamped` 1, `served_prio` 10; AEB stops before an obstacle; ESTOP latched; RESET refused while moving, accepted at standstill; CHAT answers "agent unavailable"
**Step:** review
**Base:** 0090130
**Baseline:** green (`make test`: 118 C checks, 7 pytest)

**What to build:** An operator drives the simulated car over TCP: DRIVE, ESTOP, SCENARIO and RESET reach the controller and reply as the spec says, and CHAT (serialized by its own mutex) answers "agent unavailable" until gd2 plugs in the agent.

- [x] Every valid and invalid form unit-tested: missing argument, bad number, bad reason `^[a-z_]{1,31}$`, SCENARIO 0…1000, empty CHAT
- [x] RESET while moving is `ok:false` with an error derived from the controller refusal, no hard-coded errno
- [x] End-to-end tests as in Proof

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: no, a wrong clamp or a refused RESET that is accepted is silent until the cockpit drives the car; Undone by revert: yes; Contained: no, fixes the wire format of the operator commands that cockpit, demo_cli and the host gateway send)
Seams: `proto_parse` (`proto_line.h`), `agentd_handle` with a fake backend (`agentd_core.h`), TCP of `build/host/agsim`
Baseline: `make test` green at Base (118 checks, 7 passed)

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| DRIVE/ESTOP/SCENARIO/RESET/CHAT valid and invalid forms (missing arg, bad number, reason `^[a-z_]{1,31}$` incl. 31/32 chars, 0..1000 incl. nan, empty CHAT) | unit | `test_proto_parse_commands` | SPEC TCP table "Kiểm tra" column |
| handler passes parsed values to the backend, reply fields, invalid forms never reach it, RESET refusal is `ok:false`, CHAT unavailable | unit | `test_agentd_commands` | SPEC reply column |
| `DRIVE 99 50` -> 15, 30, clamped 1, served_prio 10 | e2e | `test_drive_clamped` | SPEC envelope, "served_prio = 10" |
| AEB stops before the obstacle while DRIVE keeps asking | e2e | `test_aeb_stops_before_obstacle` | SPEC "AEB được giữ khóa" |
| ESTOP latched, RESET refused while moving, accepted at standstill | e2e | `test_estop_latched_and_reset` | SPEC RESET row |
| CHAT answers "agent unavailable" | e2e | `test_chat_unavailable` | SPEC line 219 |

## Result
