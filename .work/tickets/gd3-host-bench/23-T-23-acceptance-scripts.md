# T-23: run-bench, test-target and test-attacks acceptance scripts

**Type:** task
**Parent:** gd3-host-bench
**Requirements:** R10.5
**Blocked by:** T-20, T-21, T-22
**Status:** ready
**Tracker:** pending (issue not created yet)
**New infrastructure:** none
**Files:** scripts/run-bench.sh, scripts/test-target.sh, scripts/test-attacks.sh, host/tests/test_scripts.py
**Proof:** `make test` runs `host/tests/test_scripts.py`: the 3 scripts pass `bash -n` and print usage with `-h`; test-attacks.sh refuses to run when PING's `platform` is not `qnx` (checked against agsim); run-bench.sh runs R1, R2 through bench.sh and R4 with load_gen, pulls CSVs into `bench/results/<time>/` and calls plot.py
**Step:**
**Base:**
**Baseline:**

**What to build:** Tier 4 of the spec, the runs that produce the submission evidence. `run-bench.sh` runs the bench matrix (R1, R2, R4, 60 s each) and plots it; `test-target.sh` records process info, device permissions, `cat` of the device, the key file mode, the 3 demo screens and slog2 into `output/evidence-<time>/`; `test-attacks.sh` runs screen 3 only on QNX. Written and syntax-checked on the cloud; running them needs QNX SDP and QEMU (owner).

- [ ] No result is written by the scripts themselves; everything comes from the target's output
- [ ] test-target.sh never prints the key, only the key file's mode and owner
- [ ] Each QNX-only command carries a `verify on QNX` comment

## Test plan (added by /dev:implement-ticket)

## Result
