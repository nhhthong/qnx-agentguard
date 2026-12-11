# T-13: llm.conf parser, key loading and -c wiring

**Type:** feature
**Parent:** gd2-llm
**Requirements:** R2.7
**Blocked by:** None (can start immediately)
**Status:** in-review
**Tracker:** #31
**New infrastructure:** none
**Files:** target/core/llm_conf.{h,c}, target/sim/agsim.c, target/qnx/agentd.c, config/sim.conf, target/tests/test_core.c, host/tests/test_sim.py
**Proof:** `make test`: defaults equal the spec table; a bad line gives `agent_ready=false`; agsim with a bad conf still answers PING and TELEM, and CHAT returns `agent unavailable: <reason>` without any key text
**Step:** deliver
**Base:** f9df000
**Baseline:** green (`make test`: 432 checks, 0 failures; 19 pytest passed)

**What to build:** Parse `llm.conf` (`key = value`, `#` comments, the 9 keys and defaults of the spec), read the key file into RAM (never printed), and wire `-c` into agsim and agentd. A bad line disables the agent only; every other command keeps working.

- [x] Defaults match the spec table; unknown or malformed lines fail the load
- [x] The key is read into RAM only and appears in no log, event or reply
- [x] `-c` is used by agsim and `target/qnx/agentd.c`

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: no, a wrong default or a leaked key is silent; Undone by revert: yes, but a leaked key is not; Contained: no, T-15/T-16 build on the struct)
Seams: `llm_conf.h` (`llm_conf_parse`, `llm_conf_load`, `llm_conf_read_key`, `llm_conf_clear`); `agentd_handle` CHAT; TCP and stderr of `build/host/agsim` (pytest)
Baseline: `make test` green at Base (432 checks, 0 failures; 19 pytest passed)

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| defaults equal the spec table; empty and comment-only text keep them | unit | `test_llm_conf_defaults` | SPEC "Cấu hình LLM" table |
| all 9 keys parsed; spaces, CRLF, `#` comments; empty `api_key_file`/`ca_file` allowed; `tls = off` | unit | `test_llm_conf_parse` | SPEC table notes |
| unknown key, no `=`, bad `tls`, bad numbers, duplicate key, empty `base_url`/`model`, long value fail with `line N`, and the error never echoes the line | unit | `test_llm_conf_bad` | SPEC "Dòng sai cú pháp ..."; key rule |
| key file read into RAM, trimmed; missing, empty or malformed key file fails without key text; empty `api_key_file` = no key; `llm_conf_clear` zeroes the key | unit | `test_llm_conf_key` | SPEC step 3, "Key không bao giờ xuất hiện ..." |
| CHAT returns `agent unavailable: <reason>` when the conf failed, `agent unavailable` otherwise; PING keeps `agent_ready=false` | unit | `test_agentd_chat_conf` | ticket Proof |
| agsim with a bad conf answers PING and TELEM; CHAT gives `agent unavailable: <reason>`; a fake key is absent from replies, `EVENTS 100` and stderr; `config/sim.conf` loads | e2e | `test_sim.py::test_bad_conf_*`, `test_sim_conf_loads` | ticket Proof |

Not applicable: performance (one small file at startup), QNX behaviour beyond syntax (`make qnx-check`; file permissions are a `verify on QNX` spot).

## Result

Goal: agentd and agsim read `llm.conf` and the key at startup; a bad conf or key disables CHAT only.

What changed: `target/core/llm_conf.{h,c}` (parser over the 9 spec defaults, `llm_conf_load`, `llm_conf_read_key`, `ag_wipe`, `llm_conf_clear`); `agentd_t.agent_error` and CHAT `agent unavailable: <reason>` in `agentd_core`; `-c` wired in `target/sim/agsim.c` and `target/qnx/agentd.c` (step 3; the key is not read with `-m`); `config/sim.conf` (no key, points at `secrets/llm.key`); Makefile `CORE_SRC +=` and `AGENTD_SRC +=` lines.

Proof:
- `make test`: 552 checks, 0 failures (ASan/UBSan); check-secrets self-test ok; pytest 22 passed
- `make qnx-check` ok; `scripts/check-secrets.sh` clean
- Red first: test_core.c did not build without `agent_error`/`llm_conf`

Verdict: VERIFIED (review-code not run in this pass).

ASK: file name `llm_conf.{h,c}` (ticket) or `config.{h,c}` (SPEC repo tree)? -> `llm_conf`, matching the other gd2 tickets (`llm_http`, `mock_llm`); the SPEC tree names differ already for T-11.
ASK: `#` in the middle of a line? -> starts a comment anywhere; no value in the spec needs `#`.
ASK: duplicate key? -> a load error (`line N: duplicate key`).
ASK: value ranges the spec leaves open? -> `timeout_s` 1-3600, `temperature` 0-2, `max_tool_calls` 1-64; `base_url` must start with `http://` or `https://`; `base_url`, `model`, `manifest_file` must not be empty.
ASK: error texts? -> line number and reason only, never the line, key name or value (a key pasted into the conf must not leak); key errors name the key file path only.
ASK: key with `-m`? -> not read; the mock needs no key (SPEC "không cần QNX hay key").
ASK: key format? -> leading/trailing whitespace trimmed; any other byte outside 0x21-0x7e fails (it would break the header); read with `open`/`read` into the struct, no stdio copy; wiped on any failure.
Kept: `agent_ready` stays false and PING `model` is unchanged (`mock` or null) until the loop lands in T-15.
Kept: the manifest is not loaded here (T-12 parses it, T-15/T-17 wire it).
verify on QNX: agentd (1001:1100) can read `/data/agentguard/llm.key` 0400 owned by 1001 (comment in `target/qnx/agentd.c` step 3).

Review (/review-code, after merge; Standards, Spec, Impact, Adversary opus):
- Fixed: a key pasted into `api_key_file` was quoted in the CHAT reply and stderr: error texts no longer contain the path; a FIFO as key file (or `-c`) hung startup: files are opened non-blocking and must be regular; a failed parse left earlier lines applied: now back to defaults.
- Noted: value ranges (timeout_s 1-3600, temperature 0-2, max_tool_calls 1-64), duplicate-key rejection and the `llm_conf` file name (spec tree says `config.{h,c}`) are choices beyond the spec; `-m` with a bad conf still sets `agent_error` (T-15 decides); agsim's default conf path is relative to the working directory.
