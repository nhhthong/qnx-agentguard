# T-7: agentd for QNX with ability lock, devctl backend and the 5 real attacks

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R1.2, R1.4, R4.1, R4.2, R4.9, R5.1, R5.2, R5.3, R5.4, R5.6
**Blocked by:** T-3, T-6
**Status:** ready
**Tracker:** #9
**New infrastructure:** none
**Files:** target/qnx/agentd.c, target/qnx/cpu_hog.c, target/tests/qnx_stubs/, Makefile
**Proof:** `make qnx-check` exits 0 for all 3 QNX files; `grep -c "verify on QNX" target/qnx/*.c` lists the spots handed to the owner; `make test` still green
**Step:**
**Base:**
**Baseline:**

**What to build:** The untrusted agent process for QNX: startup in the spec's order (slog2, open the device O_RDWR or exit 1, config, lock abilities with one explicit deny+lock list before reading any network data, then events and server), a devctl backend for `agentd_core`, options `-c -b -p -m -n`, and the five attack probes run inside agentd reporting the errno, its name and `strerror` measured at run time, cleaning up if one succeeds. `cpu_hog` provides the FIFO 50 load for benchmarks.

- [ ] Ability list exactly as R4.2, ending with the root EOL entry; `-n` skips it and logs a warning event
- [ ] kill_safety, raise_prio, spawn_shell, spoof_service, crash_self as R5.1–R5.5; no errno hard-coded
- [ ] `cpu_hog -n -p -b -s` options per the bench matrix
- [ ] All three files pass `make qnx-check`; unverified QNX calls marked `/* verify on QNX */`

## Test plan (added by /dev:implement-ticket)

## Result
