# T-24: Operator ESTOP still works when all 16 connections are taken

**Type:** bug
**Parent:** review-fixes
**Requirements:** R4.3
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** none yet
**New infrastructure:** none
**Files:** target/core/server.c, target/core/server.h, host/tests/test_sim.py, .work/notes.md
**Proof:** `make test` runs a test against agsim that holds 16 idle connections open, then sends `ESTOP test` on a 17th: the reply is `ok:true`, TELEM on that path shows state ESTOP; any other request on the 17th connection still gets `too many connections`
**Step:**
**Base:**
**Baseline:**

**What to build:** Today 16 idle TCP clients fill every slot and the 17th connection, even one carrying ESTOP, gets `too many connections` (review 2026-12-12, reproduced). This breaks the safety checklist line "the operator path (ESTOP) keeps a connection slot" in `docs/agents/workflow.md`. Make the operator's ESTOP reach the controller whatever the other clients do. Recommended shape: one extra overflow connection at a time gets up to 1 s to send one line; ESTOP is executed and answered, anything else gets `too many connections`; then the connection closes. The ticket records the choice as a `D-n` line, since R4.3 says "max 16".

- [ ] With 16 connections open and idle, ESTOP on a 17th connection is executed and replies `ok:true`
- [ ] A 17th connection that sends nothing, or sends any other request, is closed within about 1 s and never blocks the accept loop for later clients
- [ ] Two overflow connections at once: the second gets `too many connections` at once
- [ ] Regression test seen red on the old code
- [ ] `make test`, `make test-tsan`, `make qnx-check` and `scripts/check-secrets.sh` pass

## Test plan (added by /dev:implement-ticket)

## Result
