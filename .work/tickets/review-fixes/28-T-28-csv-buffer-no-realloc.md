# T-28: safety_ctrl never allocates memory inside the FIFO 80 loop

**Type:** bug
**Parent:** review-fixes
**Requirements:** R3.4
**Blocked by:** None (can start immediately)
**Status:** done
**Tracker:** #70
**New infrastructure:** none
**Files:** target/qnx/safety_ctrl.c, .work/notes.md
**Proof:** `make qnx-check` passes and no allocation call remains inside the tick loop of `safety_ctrl.c`; on QNX (owner), `safety_ctrl -o /tmp/x.csv` run for 70 s without `-t` exits cleanly and its summary says how many samples were dropped
**Step:** close
**Base:** b03f307
**Baseline:** green: `make test` -> 1091 checks, 0 failures; 229 passed, 1 skipped; `make qnx-check` exit 0

**What to build:** With `-o` and no `-t`, the tick loop calls `realloc` every 60 s (safety_ctrl.c, about lines 372-378) on the SCHED_FIFO 80 thread, which can add lateness to the very loop it measures. The bench (`bench.sh` uses `-t`) and `start.sh` (no `-o`) never hit it, so the measured results are not affected. Allocate the sample buffer once before the loop (fixed size without `-t`), count samples that do not fit, and report the count at exit.

- [x] No `malloc`, `realloc` or `free` inside the tick loop
- [x] Samples beyond the buffer are counted and reported in the exit summary and slog2
- [x] `/* verify on QNX */` kept on the QNX calls touched; `make qnx-check` passes

## Test plan (added by /dev:implement-ticket)

Tier: qnx-check (QNX-only file; no QNX build or run in the cloud)
Seams: `make qnx-check` (syntax against stubs, verify tags); reading the tick loop
Baseline: `make qnx-check` at Base

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| No malloc, realloc or free in the tick loop | review + grep | `grep -n 'realloc\|malloc\|free(' target/qnx/safety_ctrl.c` -> only the pre-loop malloc and io_read's free | ticket criterion 1 |
| Drops counted and reported | review | summary line ` csv_dropped=N`, also in slog2 `exit:` | ticket criterion 2 |
| Builds against stubs, tags kept | script | `make qnx-check` -> exit 0 | ticket criterion 3 |

Not applicable:
- a run: `safety_ctrl` needs QNX; the 70 s run without `-t` is the owner's (verify on QNX)

## Result

Goal: the FIFO 80 loop of safety_ctrl never allocates memory.

What changed:
- `target/qnx/safety_ctrl.c`: the `-o` sample buffer is allocated and touched once before the loop (with `-t` the whole run, without `-t` `CSV_MAX_TICKS` = 60000, 10 min); the `realloc` every 60 s is gone. Samples past the buffer are counted; the summary line on stdout and the slog2 `exit:` line end with ` csv_dropped=N` when `-o` is set (D-22).
- `docs/SPEC.md` (outside the file list): the `-o` line says how the buffer works and names `csv_dropped=`.
- `host/tests/test_scripts.py`: the fake safety_ctrl prints the new summary line.

Proof (run in this session):
- `make qnx-check` -> exit 0; `make test` -> 1091 checks, 0 failures, 229 passed, 1 skipped; `scripts/check-secrets.sh` -> clean.
- No allocation call in the tick loop (read and grep).
- Verdict: PARTIAL: the QNX run is the owner's.

Review (`dev:review-code`, Standards, Spec, Impact, Adversary timing): Act on: notes.md in the file list but untouched -> D-22 added. Consider (taken): the test fake printed the old summary -> updated. Consider (not taken): the memset of up to 34 MB with `-t 86400` runs at FIFO 80 before the loop (tens of ms, before any tick; a cap would bring drops into bench runs); QNX may back anonymous memory at map time, making the memset redundant but harmless. Noted: nothing parses the summary line (plot.py reads the CSVs); the CSV is still written at exit at FIFO 80, as before.

Verify on QNX (owner): `safety_ctrl -o /tmp/x.csv` for 70 s without `-t`, then Ctrl-C: it exits cleanly, the CSV has about 7000 rows, the summary ends with `csv_dropped=0`.

Applied: implement-ticket, test-plan, review-code (Standards, Spec, Impact, Adversary timing)
skip: regression test: QNX-only file, no host build of safety_ctrl
