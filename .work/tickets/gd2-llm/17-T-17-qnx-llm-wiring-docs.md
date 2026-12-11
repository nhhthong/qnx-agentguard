# T-17: QNX wiring of the LLM and README mock disclosure

**Type:** task
**Parent:** gd2-llm
**Requirements:** R2.5, R7.5, R4.5
**Blocked by:** T-11, T-15, T-16
**Status:** ready
**Tracker:** #35
**New infrastructure:** none
**Files:** target/qnx/agentd.c, Makefile, target/tests/qnx_stubs/, README.md
**Proof:** `make test` and `make qnx-check` pass with the new core files; `grep "verify on QNX"` finds tags on regcomp, the OpenSSL link and the mock-flag check; README result tables still read `pending`
**Step:**
**Base:**
**Baseline:**

**What to build:** Link the new core files and TLS into the qcc `agentd` build, load conf and manifest in `target/qnx/agentd.c`, and state in the README that the mock is not an LLM, that TCP has no auth and that QEMU forwards to 127.0.0.1 only.

- [ ] Every unverifiable QNX call or link flag is tagged `/* verify on QNX */` and listed for the owner
- [ ] README says any video or submission that uses the mock says so
- [ ] No result tables are filled

## Test plan (added by /dev:implement-ticket)

## Result

## Review tier
Standards + Spec only: wiring and docs. Fixes ride in this ticket's PR.
