# T-13: llm.conf parser, key loading and -c wiring

**Type:** feature
**Parent:** gd2-llm
**Requirements:** R2.7
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** #31
**New infrastructure:** none
**Files:** target/core/llm_conf.{h,c}, target/sim/agsim.c, target/qnx/agentd.c, config/sim.conf, target/tests/test_core.c, host/tests/test_sim.py
**Proof:** `make test`: defaults equal the spec table; a bad line gives `agent_ready=false`; agsim with a bad conf still answers PING and TELEM, and CHAT returns `agent unavailable: <reason>` without any key text
**Step:**
**Base:**
**Baseline:**

**What to build:** Parse `llm.conf` (`key = value`, `#` comments, the 9 keys and defaults of the spec), read the key file into RAM (never printed), and wire `-c` into agsim and agentd. A bad line disables the agent only; every other command keeps working.

- [ ] Defaults match the spec table; unknown or malformed lines fail the load
- [ ] The key is read into RAM only and appears in no log, event or reply
- [ ] `-c` is used by agsim and `target/qnx/agentd.c`

## Test plan (added by /dev:implement-ticket)

## Result
