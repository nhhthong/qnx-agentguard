# T-28: safety_ctrl never allocates memory inside the FIFO 80 loop

**Type:** bug
**Parent:** review-fixes
**Requirements:** R3.4
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** none yet
**New infrastructure:** none
**Files:** target/qnx/safety_ctrl.c, .work/notes.md
**Proof:** `make qnx-check` passes and no allocation call remains inside the tick loop of `safety_ctrl.c`; on QNX (owner), `safety_ctrl -o /tmp/x.csv` run for 70 s without `-t` exits cleanly and its summary says how many samples were dropped
**Step:**
**Base:**
**Baseline:**

**What to build:** With `-o` and no `-t`, the tick loop calls `realloc` every 60 s (safety_ctrl.c, about lines 372-378) on the SCHED_FIFO 80 thread, which can add lateness to the very loop it measures. The bench (`bench.sh` uses `-t`) and `start.sh` (no `-o`) never hit it, so the measured results are not affected. Allocate the sample buffer once before the loop (fixed size without `-t`), count samples that do not fit, and report the count at exit.

- [ ] No `malloc`, `realloc` or `free` inside the tick loop
- [ ] Samples beyond the buffer are counted and reported in the exit summary and slog2
- [ ] `/* verify on QNX */` kept on the QNX calls touched; `make qnx-check` passes

## Test plan (added by /dev:implement-ticket)

## Result
