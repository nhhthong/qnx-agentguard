# Brief: epic gd2-llm

Goal: CHAT works end to end. agentd/agsim loads `llm.conf` and a capability manifest, runs the tool loop against an OpenAI-style endpoint (TLS via OpenSSL) or the mock LLM, and never leaks the API key. Real-LLM run (M7) waits on O-4 (key); everything else is cloud work.

Requirements (all marked decided in `.work/spec-index.md`; spec text in `docs/SPEC.md`: "Capability manifest" l.148, "Cấu hình LLM" l.159, "LLM client và vòng tool" l.237, "Mock LLM" l.300, "Tầng 2" l.469):
- R2.5 `decision` values, no TCP auth, QEMU forwards to 127.0.0.1 only
- R2.6 `manifest.json` schema subset, 4 tools, reject duplicate names and unknown actions
- R2.7 `llm.conf` keys and defaults; a bad line disables the agent only
- R4.5 LLM transport: POSIX socket + OpenSSL, TLS >= 1.2, verify peer + host, one deadline `timeout_s`, 1 MiB cap, chunked
- R4.6 chat/completions request shape, English system prompt, request buffer wiped after send
- R4.7 tool loop, layer-1 check order (tool exists -> valid JSON -> not `deny` -> matches schema), budget `max_tool_calls`, history of 6 turns, non-executed calls logged as `tool` events
- R4.8 API key never in log, event or TCP reply
- R7.4 mock LLM (`target/core/mock_llm.c`): fixed rule table, OpenAI-format JSON, model always `mock`, enabled by `/data/agentguard/mock`
- R7.5 any video or submission using the mock says so
- R10.3 tier 2 tests: `host/tests/test_tls.py` (4 cases, key never in reply)

Decisions and notes that bind it: CLAUDE.md section 7 (never hard-code results; mock reported as model `mock`; keys only in `*.key` or `secrets/`, never logged or returned; `target/core` portable C11; SPDX header; `make test` and `make qnx-check` pass). D-11: DRIVE keeps EINVAL for a small buffer. D-12: `EVENTS 100` is about 7 KB.

Code today (main @ b40091a): `target/core/agentd_core.c` has `chat_reply()` returning `ok:false`, error `agent unavailable`; `agentd_t` has `model`, `agent_ready`, `events`, backend table `telem/drive/estop/scenario/reset`; `proto_line.c` parses CHAT; `events.{h,c}` ring (kind <= 15 chars, detail <= 63); `server.c` thread per connection; `target/sim/agsim.c` (`-m` sets model "mock", `-c` conf parsed but ignored) and `target/qnx/agentd.c` (`-c` ignored, `-m` sets model). cJSON vendored. Host build already links `-lssl -lcrypto` with `-DAG_HAVE_TLS`; qcc build of agentd has no TLS yet. Tests: `target/tests/test_core.c` (unit, ASan/UBSan), `host/tests/test_sim.py` (agsim over TCP), `make test`, `make qnx-check` (stubs). No mock_llm, no manifest loader, no HTTP client, `config/` has no manifest.json yet (check `ls config`).

Constraints: vertical slices, each verifiable alone, one session, no PR size cap. Tests belong to the ticket whose behaviour they prove. Infrastructure arrives with the first ticket that needs it (Infrastructure table: DeepSeek API access waits on O-4; do not cut a ticket that needs the real key).
