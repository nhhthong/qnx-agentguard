# T-23: run-bench, test-target and test-attacks acceptance scripts

**Type:** task
**Parent:** gd3-host-bench
**Requirements:** R10.5
**Blocked by:** T-20, T-21, T-22
**Status:** done
**Tracker:** #57
**New infrastructure:** none
**Files:** scripts/run-bench.sh, scripts/test-target.sh, scripts/test-attacks.sh, host/tests/test_scripts.py
**Proof:** `make test` runs `host/tests/test_scripts.py`: the 3 scripts pass `bash -n` and print usage with `-h`; test-attacks.sh refuses to run when PING's `platform` is not `qnx` (checked against agsim); run-bench.sh runs R1, R2 through bench.sh and R4 with load_gen, pulls CSVs into `bench/results/<time>/` and calls plot.py
**Step:** close
**Base:** cf102a5
**Baseline:** `make test`: 1050 checks, 0 failures; 195 passed, 1 skipped

**What to build:** Tier 4 of the spec, the runs that produce the submission evidence. `run-bench.sh` runs the bench matrix (R1, R2, R4, 60 s each) and plots it; `test-target.sh` records process info, device permissions, `cat` of the device, the key file mode, the 3 demo screens and slog2 into `output/evidence-<time>/`; `test-attacks.sh` runs screen 3 only on QNX. Written and syntax-checked on the cloud; running them needs QNX SDP and QEMU (owner).

- [x] No result is written by the scripts themselves; everything comes from the target's output
- [x] test-target.sh never prints the key, only the key file's mode and owner
- [x] Each QNX-only command carries a `verify on QNX` comment

## Test plan (added by /dev:implement-ticket)

Tier: standard (Seen: yes, the scripts run here against stand-ins for ssh, scp and the host programs, and the platform check against agsim and a fake QNX target; Undone: yes; Contained: 3 new scripts).
- All 3: `bash -n`, SPDX, `-h` usage that runs nothing; pidin, slog2info, slay lines carry `verify on QNX`.
- test-attacks and test-target: refuse agsim (platform not qnx) with exit 2 and no ssh or demo; no target -> exit 2; on a fake QNX target, screen 3 (attacks) or all screens with `--out` the evidence folder.
- test-target: target-facts.txt and slog2.txt written; the key file is only `ls -l`'d; supervisor.log and slog2 read after the screens; the demo's exit code is the script's.
- run-bench: R1, R2, then R4; load_gen starts only after bench.sh says the new agentd runs, for 5 s less than the run; 6 files copied to bench/results/<time>/; plot.py on that folder; bad seconds refused; R4 that never starts agentd fails without load; a failed load leaves R4 out and exits 1.

## Result

Goal: the tier 4 runs that produce the submission evidence, with every number from the target.

What changed:
- `scripts/run-bench.sh [seconds]`: bench.sh R1 and R2 over ssh; R4 in the background, waiting for bench.sh's "agentd started" line before load_gen runs 200 requests/s for seconds - 5; copies R1/R2/R4 csv and txt plus load_gen.json and bench-R4.log into bench/results/<time>/ and runs plot.py. A failed load leaves R4 out (results.md lists it as missing) and exits 1. Ctrl-C slays safety_ctrl on the target, so bench.sh restarts the demo stack.
- `scripts/test-target.sh`: refuses a non-QNX target; writes output/evidence-<time>/target-facts.txt (pidin, pidin user, device ls -l and one read, key file ls -l, supervisor.log after the screens), demo-<time>.json for all 3 screens and slog2.txt.
- `scripts/test-attacks.sh`: refuses a non-QNX target; demo screen 3 into output/.
- Review fixes: the R4 load now waits for the new agentd (it hit the old one that bench.sh stops); supervisor.log read after screen 3 so it shows the crash_self restart (AC6); Ctrl-C reaches the target bench; the verify-tag test also covers pidin, slog2info and waitfor.

Proof (run in this session on the current code):
- `make test` -> `1050 checks, 0 failures`, `214 passed, 1 skipped` (pytest 75.6 s); `make qnx-check` -> exit 0; `scripts/check-secrets.sh` -> clean.
- Seen red: platform check turned off -> `test_acceptance_refuses_simulator` fails; `cat` of the key added -> `test_target_evidence` fails; wait for the agentd line removed -> `test_run_bench` and `test_run_bench_r4_failure` fail.

Verdict: VERIFIED against stand-ins and agsim on the cloud. The real runs need the QNX target (O-3, O-5); their output is the evidence.

Verify on QNX (owner): `pidin` and `pidin user` columns (priority 80 and 10, users ctrl and agent); `slog2info -b safety_ctrl` / `-b agentd`; `slay safety_ctrl` ends bench.sh cleanly on Ctrl-C.

Pre-existing: none red at Base.

Decisions:
- ASK: a failed load_gen in R4 -> R4 left out and exit 1, rather than plotting an unloaded run as R4.
- ASK: test-target.sh also refuses a non-QNX target (the spec says so only for test-attacks), because its output is the submission evidence.

Follow-ups:
- Noted: the ssh options are repeated in deploy, put-key, run-bench and test-target.
- Noted: pytest is at about 76 s of the 100 s Makefile limit.

Applied: implement-ticket, test-plan (tier standard), review-code (Standards, Spec), JUDGMENT.md
skip: adversary: the key is only listed; input surface is the target's own output
