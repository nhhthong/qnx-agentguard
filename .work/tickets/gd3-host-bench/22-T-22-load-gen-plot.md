# T-22: load_gen and plot.py for the safety_ctrl bench results

**Type:** feature
**Parent:** gd3-host-bench
**Requirements:** R6.8, R10.6
**Blocked by:** T-18
**Status:** done
**Tracker:** #56
**New infrastructure:** none (matplotlib already in host/requirements.txt)
**Files:** host/load_gen.py, bench/plot.py, host/tests/test_bench.py, host/tests/fixtures/, target/core/server.c
**Proof:** `make test` runs `host/tests/test_bench.py`: `load_gen.py` against `agsim -m` reaches close to its target rate alternating `DRIVE 5` and `TELEM` and prints the achieved rate and RTT p50/p99; `plot.py` on a small fixture CSV set writes `results.md` (p50, p99, max, misses and % per run) and `lateness.png` (CDF, log axis, 2 ms deadline line), with the numbers taken from the CSVs
**Step:** close
**Base:** e51275a
**Baseline:** `make test`: 1050 checks, 0 failures; 144 passed

**What to build:** The tools behind the bench numbers. `load_gen.py` sends 200 requests/s to agentd for R4. `plot.py` turns the CSVs from `bench/results/<time>/` into `results.md` and `lateness.png` for runs R1, R2 and R4. Both are framed as measurements of this project's own software: the headings say "safety_ctrl tick lateness", never a QNX performance figure or a comparison with another scheduler or OS (D-18). Runs fully on the cloud with fixtures; real numbers come from the owner's QNX run.

- [x] No R3 and no scheduler or OS comparison in any output
- [x] Every number in `results.md` comes from the input CSVs; nothing is hard-coded
- [x] Missing or empty CSVs are reported, not plotted as zeros

## Test plan (added by /dev:implement-ticket)

Tier: light (Seen: yes, numbers are checked against fixtures; Undone: yes; Contained: yes, new tools; the server.c change is covered by the rate test).
- load_gen against agsim -m at 200/s for 2 s: at least 180 req/s, no errors, RTT p50 <= p99, JSON matches the printed line; dead target exits 2.
- plot.py on fixtures with hand-computed rows (R1 200 ticks, R2 with 2 misses), R4 missing reported with the rate from load_gen.json; empty, header-less, bad value and short-row CSVs reported, no plot; R1 misses flagged; no R3 and no comparison words.
- PNG (CI, matplotlib): file written; log x axis, deadline line at 2000 us, CDF ends at 1.

## Result

Goal: the R4 load and the bench summary, from measured data only.

What changed:
- `host/load_gen.py`: one connection, paced at `--rate` (200) for `--seconds`, alternating `DRIVE 5` and `TELEM`, no catch-up bursts; waits for the target first (`--wait`); prints the rate reached and RTT p50/p99; `--json` for run-bench.sh.
- `bench/plot.py <dir>`: reads R1/R2/R4.csv, writes results.md (ticks, p50, p99, max, misses > 2 ms, %, nearest rank over every tick) titled "safety_ctrl tick lateness" with the D-18 sentence, and lateness.png (CDF, log axis, 2 ms line). Missing or bad CSVs are named in the table and left out of the plot; R4's row carries the rate from load_gen.json; R1 misses are flagged.
- `target/core/server.c`: `send_line` sends the reply and its newline in one send. The two sends made each reply wait about 40 ms (Nagle with the client's delayed ACK), so one connection topped out at 22.8 req/s and R4 could not reach 200/s, on agsim and on agentd (same file).
- Review fixes: R4 configuration from load_gen.json instead of a fixed string; PNG properties tested; R1 miss note; matplotlib missing is a message, not a traceback.

Proof (run in this session on the current code):
- `make test` -> `1050 checks, 0 failures`, `152 passed, 1 skipped` (the PNG test skips here without matplotlib; CI installs it); `make test-tsan` -> `1050 checks, 0 failures`; `make qnx-check` -> exit 0; `scripts/check-secrets.sh` -> clean.
- Seen red: with the old server.c, `test_load_gen_reaches_rate` fails at 22.7 req/s, RTT p50 44025 us; with the fix load_gen reached 200.5 req/s, RTT p50 221 us.

Verdict: VERIFIED on agsim; the PNG checks run in CI. Real numbers come from the owner's QNX run (T-23).

Pre-existing: none red at Base.

Decisions:
- ASK: server.c is outside the ticket's files -> changed here, because R4 needs 200 requests/s and the two-send reply capped it at about 23; TCP_NODELAY and several load_gen connections were the alternatives.
- ASK: percentile method -> nearest rank over every tick in the CSV, stated in results.md; safety_ctrl's own summary line uses 10 us buckets and can differ by up to 10 us.

Follow-ups:
- Noted: `DEADLINE_US` repeats `AG_DEADLINE_MISS_US`; `percentile()` is in both load_gen.py and plot.py.
- The 180 req/s threshold depends on the CI runner's load.

Applied: implement-ticket, test-plan (tier light), review-code (Standards, Spec), JUDGMENT.md
skip: adversary: no new input surface; the server.c change keeps the same bytes on the wire
