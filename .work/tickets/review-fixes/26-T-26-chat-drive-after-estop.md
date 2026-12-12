# T-26: A CHAT never drives after an ESTOP that lands mid-tool-call

**Type:** bug
**Parent:** review-fixes
**Requirements:** R4.7, R4.4
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** none yet
**New infrastructure:** none
**Files:** target/core/agentd_core.c, target/core/agentd_core.h, target/tests/test_core.c, .work/notes.md
**Proof:** `make test` and `make test-tsan` run a `test_core.c` case that fires an operator ESTOP between the CHAT tool loop's `stop_gen` check and its DRIVE: the DRIVE is not applied, the tool result says it was stopped, and keepalive stays off
**Step:**
**Base:**
**Baseline:**

**What to build:** The tool loop reads `stop_gen` (agentd_core.c, about line 273) and only later calls `agent_drive`, which takes the keepalive mutex (about line 298). An ESTOP that lands in between bumps `stop_gen` and turns keepalive off, then the stale DRIVE stores its speed and turns keepalive back on (TELEM shows keepalive on while ESTOP is latched). If an accepted RESET also lands in that window, the stale DRIVE moves the car on a request the operator already stopped (D-15 intent broken). The window holds no LLM call, so it is narrow, but nothing closes it. Do the `stop_gen` check and the drive under the same keepalive mutex, so an ESTOP either comes before (DRIVE refused) or after (DRIVE undone). The source is silent on whether an accepted RESET should also bump `stop_gen`: settle it in this ticket and record a `D-n` line.

- [ ] The check and the DRIVE are one step under the keepalive mutex; lock order stated in a comment
- [ ] ESTOP injected between the check and the DRIVE (test seam in the backend) -> no DRIVE reaches the backend, keepalive stays off
- [ ] Decision on RESET and `stop_gen` recorded as `D-n`, with a test for the chosen behaviour
- [ ] Regression test seen red on the old code
- [ ] `make test`, `make test-tsan` and `make qnx-check` pass

## Test plan (added by /dev:implement-ticket)

## Result
