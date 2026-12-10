# T-3: safety_ctrl for QNX, checked with stub headers

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R1.1, R1.3, R2.3, R3.5, R3.6, R8.2, R10.4
**Blocked by:** T-2, T-5, T-8
**Status:** ready
**Tracker:** #5
**New infrastructure:** none
**Files:** target/qnx/safety_ctrl.c, target/core/devctl_check.h, target/core/devctl_check.c, target/tests/test_core.c, target/tests/qnx_stubs/, Makefile
**Proof:** `make test` runs the portable devctl validation tests (EBADMSG, EPERM, EINVAL, EBUSY, ENOTTY); `make qnx-check` exits 0 with safety_ctrl.c; every QNX call not compiled by qcc carries `/* verify on QNX */`
**Step:**
**Base:**
**Baseline:**

**What to build:** The trusted controller process for QNX: a 10 ms timer pulse loop at SCHED_FIFO 80 measuring lateness with `ClockCycles()`, a resource manager at `/dev/agentguard/vehicle` (0660 ctrl:agctl) whose devctl handlers check data length and write permission and report the client's priority as `served_prio`, a `read()` that returns one JSON telemetry line, CSV output and an exit summary, and privilege drop (keep priority ability, deny+lock spawn/fork, setgid/setuid) with options `-p -r -t -o -u -g`. It compiles against stubs here; the owner builds it with qcc.

- [ ] Timer + pulse + private channel loop; lateness and baseline reset after 10 periods late
- [ ] resmgr: devctl DRIVE/ESTOP/SCENARIO/TELEM/RESET with EPERM, EBADMSG, EINVAL, EBUSY, ENOTTY as specified; `served_prio` = client priority
- [ ] `io_read` builds the JSON line, honours offset, replies with `MsgReply` + `_RESMGR_NOREPLY`
- [ ] PID file, ability changes, uid/gid drop with warning on failure; slog2 logging of ESTOP with reason and client priority
- [ ] devctl request validation (length, write permission, range, standstill for RESET, unknown command) is a portable function in `target/core`, unit-tested; the QNX handler only maps it
- [ ] `io_read` reuses the telemetry JSON builder from T-5

## Test plan (added by /dev:implement-ticket)

## Result
