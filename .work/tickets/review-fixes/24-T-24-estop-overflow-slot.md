# T-24: Operator ESTOP still works when all 16 connections are taken

**Type:** bug
**Parent:** review-fixes
**Requirements:** R4.3
**Blocked by:** None (can start immediately)
**Status:** done
**Tracker:** #66
**New infrastructure:** none
**Files:** target/core/server.c, target/core/server.h, host/tests/test_sim.py, .work/notes.md
**Proof:** `make test` runs a test against agsim that holds 16 idle connections open, then sends `ESTOP test` on a 17th: the reply is `ok:true`, TELEM on that path shows state ESTOP; any other request on the 17th connection still gets `too many connections`
**Step:** close
**Base:** 3cc8d89
**Baseline:** green: `make test` -> 1050 checks, 0 failures; 214 passed, 1 skipped

**What to build:** Today 16 idle TCP clients fill every slot and the 17th connection, even one carrying ESTOP, gets `too many connections` (review 2026-12-12, reproduced). This breaks the safety checklist line "the operator path (ESTOP) keeps a connection slot" in `docs/agents/workflow.md`. Make the operator's ESTOP reach the controller whatever the other clients do. Recommended shape: one extra overflow connection at a time gets up to 1 s to send one line; ESTOP is executed and answered, anything else gets `too many connections`; then the connection closes. The ticket records the choice as a `D-n` line, since R4.3 says "max 16".

- [x] With 16 connections open and idle, ESTOP on a 17th connection is executed and replies `ok:true`
- [x] A 17th connection that sends nothing, or sends any other request, is closed within about 1 s and never blocks the accept loop for later clients
- [x] Two overflow connections at once: the second gets `too many connections` at once
- [x] Regression test seen red on the old code
- [x] `make test`, `make test-tsan`, `make qnx-check` and `scripts/check-secrets.sh` pass

## Test plan (added by /dev:implement-ticket)

Tier: full (network path, safety checklist line "the operator path (ESTOP) keeps a connection slot")
Seams: TCP line protocol of agsim (`server_run` + `agentd_handle`), as an operator client sees it
Baseline: `make test` at Base

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| ESTOP on a 17th connection runs, TELEM shows ESTOP, other requests refused | integration | `test_estop_on_overflow_connection` | ticket Proof line |
| Silent overflow closed within ~1 s, second overflow refused at once, slot reused | integration | `test_overflow_connection_bounded` | ticket criteria 2 and 3 |
| A trickling refused client does not hold the overflow slot | integration | `test_overflow_trickle_frees_slot` | ticket criterion 2 (review finding) |
| 2048-byte ESTOP + CR LF accepted, as on a normal connection | integration | `test_overflow_estop_full_length_crlf` | R4.3 line limit, conn_main (review finding) |
| crash_self drops the overflow connection too | integration | `test_crash_self_drops_overflow_connection` | `drop_all_connections` contract (review finding) |

Not applicable:
- unit test in test_core.c: the server has no unit seam; agsim drives the real code

## Result

Goal: the operator's ESTOP reaches the controller even when 16 idle clients hold every slot.

What changed:
- `target/core/server.c`: when all slots are taken, one overflow connection at a time (`overflow_fd`) runs on its own thread with 1 s to send one line; ESTOP (by `proto_parse`) goes to the handler and is answered, anything else gets `too many connections`; the drain after the reply is capped at 200 ms in total; `drop_all_connections` also shuts the overflow connection. A second overflow connection is refused at once, as before.
- Review fixes (same PR): drain bounded by a total deadline (a trickling peer held the slot ~10 s and the operator ESTOP was refused); read buffer one byte larger (a 2048-byte ESTOP + CR LF was refused only on the overflow path); simulated restart now drops the overflow connection.
- Decision D-19 in `.work/notes.md`.

Proof (run in this session on the current code):
- `make test` -> `1050 checks, 0 failures`, `219 passed, 1 skipped`; `make test-tsan` -> `1050 checks, 0 failures`; `make qnx-check` -> exit 0; `scripts/check-secrets.sh` -> clean.
- Seen red: the 5 new tests against server.c at Base -> 5 failed, 26 passed; the 3 review tests also failed on the first version of the fix before the review fixes.
- Verdict: VERIFIED

Review (`dev:review-code`, five axes, run in parallel): Act on: drain unbounded (Standards, Spec, Impact, Adversary timing + inputs), buffer one byte short (Adversary inputs), overflow connection not dropped on restart (Impact, Adversary timing), D-19 missing (Standards, Spec): all fixed with a regression test each. Consider: `test_connection_limit` now waits ~1 s for its silent 17th client (still passes; immediate refusal covered by `test_overflow_connection_bounded`). Noted: a hostile client reconnecting in a loop can keep the one overflow slot busy (written in D-19); on the overflow path a malformed request gets the generic refusal, not its specific error. Dismissed: none.

Verify on QNX: no new QNX call; agentd uses the same `server_run`, so the overflow path should be checked once on the target with 16 idle clients.

Applied: implement-ticket, test-plan, review-code (Standards, Spec, Impact, Adversary timing, Adversary inputs)
skip: debug-diagnose: cause known from the review reproduction
