# T-20: Target start, stop and bench scripts, image snippets, conf example and secpol plan

**Type:** task
**Parent:** gd3-host-bench
**Requirements:** R9.3, R9.6, R9.7, R8.5, R0.5
**Blocked by:** None (can start immediately)
**Status:** done
**Tracker:** #54
**New infrastructure:** none
**Files:** image/target/start.sh, image/target/stop.sh, image/target/bench.sh, image/local/snippets/passwd_file.custom, image/local/snippets/group_file.custom, image/local/snippets/post_start.custom, config/llm.conf.example, policy/README.md, host/tests/test_scripts.py
**Proof:** `make test` runs `host/tests/test_scripts.py`: every script passes `sh -n`; start.sh starts safety_ctrl at FIFO 80 as 1000:1100 and the agentd supervisor loop with `on -u 1001:1100 -p 10`, adds `-m` when the mock flag file exists; the snippets define ctrl 1000, agent 1001 and agctl 1100 with both users; `config/llm.conf.example` parses with the llm.conf parser and holds no key
**Step:** close
**Base:** c5fb8f4
**Baseline:** `make test`: 1050 checks, 0 failures; 79 passed

**What to build:** Everything that lives on the target under `/data/agentguard` and in the image snippets, so the owner can deploy without rebuilding the image. `start.sh` follows the spec's start-up block (safety_ctrl, wait for the device, supervisor loop restarting agentd after 1 s and logging to `supervisor.log`); `stop.sh` stops the supervisor by PID then slays agentd and safety_ctrl; `bench.sh` runs safety_ctrl for R1 and R2 (60 s, CSV out, with `cpu_hog` for R2). `policy/README.md` holds the secpol level B plan as a stretch goal (at most 4 hours). Written and syntax-checked on the cloud; running them needs QNX SDP and QEMU (owner).

- [x] Each QNX-only command (`on`, `waitfor`, `slay`, `pidin`) carries a `verify on QNX` comment
- [x] bench.sh has no R3 and no comparison of QNX scheduling policies; its output is safety_ctrl's own tick lateness
- [x] No key, password or token in any file

## Test plan (added by /dev:implement-ticket)

Tier: light (Seen: no, the scripts only run on QNX; Undone: yes; Contained: yes, new files, nothing calls them yet).
- `sh -n` on the 3 scripts and post_start.custom.
- Shell runs on Linux with stand-ins for `on`, `waitfor`, `slay`, `chown` and the binaries (`host/tests/test_scripts.py`): start.sh arguments, supervisor restart after 1 s, `-m` with the mock flag, the script returns while its jobs run (as over ssh), stop.sh stops everything and nothing restarts; start without the device and a second start fail cleanly; bench.sh R1, R2, R4 write the CSV and summary, cpu_hog only in R2, agentd only in R4, the demo stack comes back; R3 and bad seconds refused.
- Every `on`, `waitfor`, `slay`, `pidin` line has a `verify on QNX` tag.
- Snippet ids and members; llm.conf.example loads with the parser (agsim stops only at the missing key file) and holds no key.

## Result

Goal: what deploy.sh puts on the target and into the image, written and checked off QNX.

What changed:
- `image/target/start.sh`, `stop.sh`, `bench.sh` (on /data/agentguard; `AG` overridable for tests). start.sh follows the spec block; it refuses a second start and stops safety_ctrl again when the device does not appear; background jobs let go of stdin/stdout so `ssh target start.sh` returns. stop.sh stops the supervisor by PID, slays agentd and safety_ctrl, and waits up to 5 s for the device path to go. bench.sh `R1|R2|R4 [seconds]` writes `bench/<run>.csv` and `bench/<run>.txt`, runs cpu_hog for R2 and agentd for R4, and restarts the demo stack after the run, also on Ctrl-C.
- `image/local/snippets/`: ctrl 1000, agent 1001, agctl 1100 with both; post_start clears a stale supervisor.pid and runs start.sh when deployed.
- `config/llm.conf.example`: the spec defaults, no key. `policy/README.md`: level A (what the build does) and the level B plan as a stretch goal.
- Review fixes: SPDX in post_start; R4 fails when the device does not appear (no CSV labelled R4 without agentd); device-path race after stop; start.sh idempotent and no stray safety_ctrl; trap in bench.sh; stronger key scan and cpu_hog check in tests.

Proof (run in this session on the current code):
- `make test` -> `1050 checks, 0 failures`, `98 passed` (67 s wall); `make qnx-check` -> exit 0; `scripts/check-secrets.sh` -> `check-secrets: clean`; test_scripts.py 6 runs in a row all green.
- Seen red: with the supervisor's redirection removed, `test_start_supervises_agentd_then_stop` times out (start.sh never returns, as ssh would hang); with one `verify on QNX` tag removed from bench.sh, `test_qnx_commands_carry_verify_tag[bench.sh]` fails.

Verdict: VERIFIED off QNX. Running the scripts on the target waits on O-3 (SDP) and O-5 (KVM).

Pre-existing: none red at Base.

Decisions:
- ASK: R4 on the target (the spec runs R4 from run-bench.sh with load_gen) -> bench.sh R4 runs the timed safety_ctrl plus agentd; run-bench.sh (T-23) starts load_gen once PING answers.
- ASK: bench.sh leaves the demo stack running after a run -> yes, so the target stays ready for the demo.
- ASK: secpol "level B" is not defined in the spec -> defined in policy/README.md as one secpol type per process; level A is the current uid/ability isolation.

Follow-ups:
- Verify on QNX: `on -u 1001:1100 -p 10` (R12.8); `waitfor` exit code on timeout; `slay` by name and its exit code; the device path disappearing when safety_ctrl exits; snippet names `passwd_file.custom`, `group_file.custom`, `post_start.custom` and that /data is mounted when post_start runs (R12.6); passwd field `x` with no shadow entry and shell `/bin/false` for service users; `chown` of /data/agentguard/bench.
- Noted: logs under /data/agentguard/log grow without bound; `scripts/check-verify-tags.sh` scans only C, the shell tags are enforced by test_scripts.py.
- `make test` is at 67 s of the 100 s timeout; T-19 and T-22 add tests.

Applied: implement-ticket, test-plan (tier light), review-code (Standards, Spec), JUDGMENT.md
skip: review-impact, adversary: new files with no callers, no safety code or secrets handled
