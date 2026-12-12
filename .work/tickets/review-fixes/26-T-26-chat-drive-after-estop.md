# T-26: A CHAT never drives after an ESTOP that lands mid-tool-call

**Type:** bug
**Parent:** review-fixes
**Requirements:** R4.7, R4.4
**Blocked by:** None (can start immediately)
**Status:** done
**Tracker:** #68
**New infrastructure:** none
**Files:** target/core/agentd_core.c, target/core/agentd_core.h, target/tests/test_core.c, .work/notes.md
**Proof:** `make test` and `make test-tsan` run a `test_core.c` case that fires an operator ESTOP between the CHAT tool loop's `stop_gen` check and its DRIVE: the DRIVE is not applied, the tool result says it was stopped, and keepalive stays off
**Step:** close
**Base:** a7f8e77
**Baseline:** green: `make test` -> 1050 checks, 0 failures; 229 passed, 1 skipped

**What to build:** The tool loop reads `stop_gen` (agentd_core.c, about line 273) and only later calls `agent_drive`, which takes the keepalive mutex (about line 298). An ESTOP that lands in between bumps `stop_gen` and turns keepalive off, then the stale DRIVE stores its speed and turns keepalive back on (TELEM shows keepalive on while ESTOP is latched). If an accepted RESET also lands in that window, the stale DRIVE moves the car on a request the operator already stopped (D-15 intent broken). The window holds no LLM call, so it is narrow, but nothing closes it. Do the `stop_gen` check and the drive under the same keepalive mutex, so an ESTOP either comes before (DRIVE refused) or after (DRIVE undone). The source is silent on whether an accepted RESET should also bump `stop_gen`: settle it in this ticket and record a `D-n` line.

- [x] The check and the DRIVE are one step under the keepalive mutex; lock order stated in a comment
- [x] ESTOP injected between the check and the DRIVE (test seam in the backend) -> no DRIVE reaches the backend, keepalive stays off
- [x] Decision on RESET and `stop_gen` recorded as `D-n`, with a test for the chosen behaviour
- [x] Regression test seen red on the old code
- [x] `make test`, `make test-tsan` and `make qnx-check` pass

## Test plan (added by /dev:implement-ticket)

Tier: full (safety: a stop that does not hold)
Seams: `agentd_t.before_tool_drive` hook, called in the CHAT tool loop right before a DRIVE tool call; fake backend (`fk`) and fake LLM in `test_core.c`
Baseline: `make test` at Base

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| Operator ESTOP between the check and the DRIVE -> no DRIVE, result says stopped, keepalive off | unit | `test_chat_estop_between_check_and_drive` | ticket criterion 2 |
| Accepted RESET in the same window -> no DRIVE; refused RESET -> DRIVE runs | unit | `test_chat_reset_between_check_and_drive` | D-20 |
| Agent's own `emergency_stop` ends its CHAT: a later DRIVE in the same reply is rejected | unit | `test_chat_agent_estop_then_drive` | review (Adversary) |
| No data race on stop_gen, keepalive or the fake backend | tsan | `make test-tsan` | ticket criterion 5 |

Not applicable:
- a deterministic test for a stop while the CHAT request is being built: no seam there; covered by reading `stop_gen` first in `chat_reply`

## Result

Goal: a CHAT never drives after an ESTOP or an accepted RESET that lands while it runs.

What changed:
- `target/core/agentd_core.c`: `agent_drive` checks the CHAT's `stop_gen` under the keepalive mutex (the one ESTOP and RESET take) and returns -1 if it moved; the tool result then says "stopped by the operator or a restart since this request began". `agent_estop` bumps `stop_gen` under that mutex, so the agent's own `emergency_stop` ends its CHAT too. An accepted RESET bumps it (D-20). `chat_reply` reads `stop_gen` first, before the request is built. Lock order comment: chat_mu, then the keepalive mutex, then the backend.
- `target/core/agentd_core.h`: test seam `before_tool_drive` (NULL in agentd and agsim).
- `target/tests/test_core.c`: 3 tests.

Proof (run in this session on the current code):
- `make test` -> `1069 checks, 0 failures`, `229 passed, 1 skipped`; `make test-tsan` -> `1069 checks, 0 failures`; `make qnx-check` -> exit 0; `scripts/check-secrets.sh` -> clean.
- Seen red: the new tests with the seam only on the old logic -> 4 failures; the agent-ESTOP test without the bump in `agent_estop` -> fails (the DRIVE after the stop ran).
- Verdict: VERIFIED

Review (`dev:review-code`, Standards, Spec, Impact, Adversary inputs): Act on: the agent's own `emergency_stop` did not end its CHAT (a later DRIVE in the same reply drove and turned keepalive back on) -> bump in `agent_estop`, test added; `stop_gen` read after the request was built -> read at CHAT entry; TSan race in the RESET test (keepalive thread writes `fk`) -> keepalive stopped before the check; D-20 missing -> added; lock-order comment wrong -> fixed. Consider: after an accepted RESET a stale CHAT can still run another LLM round or the agent's ESTOP tool (safe direction, not changed); the tests do not pin where the mutex is taken (a 20 s TSan stress run showed 0 stale drives); -1 is a sentinel, never an errno. Noted: `sim_die` in agsim.c disarms before `agentd_chat_clear` bumps `stop_gen` (I-9, sim only); a malformed DRIVE argument after a stop now reports the schema error, nothing drives.

ASK: test seam in the backend, as the ticket says? -> no: the backend's drive runs under the keepalive mutex, so an ESTOP fired from there would deadlock; the seam sits in `agentd_t` just before `agent_drive`.

Verify on QNX: none needed for the fix itself (portable core). Optional: CHAT "drive at 5" then operator ESTOP while the LLM answers -> TELEM keepalive off and speed 0.

Applied: implement-ticket, test-plan, review-code (Standards, Spec, Impact, Adversary inputs)
skip: none
