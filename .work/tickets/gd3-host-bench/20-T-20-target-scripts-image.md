# T-20: Target start, stop and bench scripts, image snippets, conf example and secpol plan

**Type:** task
**Parent:** gd3-host-bench
**Requirements:** R9.3, R9.6, R9.7, R8.5, R0.5
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** pending (issue not created yet)
**New infrastructure:** none
**Files:** image/target/start.sh, image/target/stop.sh, image/target/bench.sh, image/local/snippets/passwd_file.custom, image/local/snippets/group_file.custom, image/local/snippets/post_start.custom, config/llm.conf.example, policy/README.md, host/tests/test_scripts.py
**Proof:** `make test` runs `host/tests/test_scripts.py`: every script passes `sh -n`; start.sh starts safety_ctrl at FIFO 80 as 1000:1100 and the agentd supervisor loop with `on -u 1001:1100 -p 10`, adds `-m` when the mock flag file exists; the snippets define ctrl 1000, agent 1001 and agctl 1100 with both users; `config/llm.conf.example` parses with the llm.conf parser and holds no key
**Step:**
**Base:**
**Baseline:**

**What to build:** Everything that lives on the target under `/data/agentguard` and in the image snippets, so the owner can deploy without rebuilding the image. `start.sh` follows the spec's start-up block (safety_ctrl, wait for the device, supervisor loop restarting agentd after 1 s and logging to `supervisor.log`); `stop.sh` stops the supervisor by PID then slays agentd and safety_ctrl; `bench.sh` runs safety_ctrl for R1 and R2 (60 s, CSV out, with `cpu_hog` for R2). `policy/README.md` holds the secpol level B plan as a stretch goal (at most 4 hours). Written and syntax-checked on the cloud; running them needs QNX SDP and QEMU (owner).

- [ ] Each QNX-only command (`on`, `waitfor`, `slay`, `pidin`) carries a `verify on QNX` comment
- [ ] bench.sh has no R3 and no comparison of QNX scheduling policies; its output is safety_ctrl's own tick lateness
- [ ] No key, password or token in any file

## Test plan (added by /dev:implement-ticket)

## Result
