# T-22: load_gen and plot.py for the safety_ctrl bench results

**Type:** feature
**Parent:** gd3-host-bench
**Requirements:** R6.8, R10.6
**Blocked by:** T-18
**Status:** ready
**Tracker:** pending (issue not created yet)
**New infrastructure:** none (matplotlib already in host/requirements.txt)
**Files:** host/load_gen.py, bench/plot.py, host/tests/test_bench.py, host/tests/fixtures/
**Proof:** `make test` runs `host/tests/test_bench.py`: `load_gen.py` against `agsim -m` reaches close to its target rate alternating `DRIVE 5` and `TELEM` and prints the achieved rate and RTT p50/p99; `plot.py` on a small fixture CSV set writes `results.md` (p50, p99, max, misses and % per run) and `lateness.png` (CDF, log axis, 2 ms deadline line), with the numbers taken from the CSVs
**Step:**
**Base:**
**Baseline:**

**What to build:** The tools behind the bench numbers. `load_gen.py` sends 200 requests/s to agentd for R4. `plot.py` turns the CSVs from `bench/results/<time>/` into `results.md` and `lateness.png` for runs R1, R2 and R4. Both are framed as measurements of this project's own software: the headings say "safety_ctrl tick lateness", never a QNX performance figure or a comparison with another scheduler or OS (D-18). Runs fully on the cloud with fixtures; real numbers come from the owner's QNX run.

- [ ] No R3 and no scheduler or OS comparison in any output
- [ ] Every number in `results.md` comes from the input CSVs; nothing is hard-coded
- [ ] Missing or empty CSVs are reported, not plotted as zeros

## Test plan (added by /dev:implement-ticket)

## Result
