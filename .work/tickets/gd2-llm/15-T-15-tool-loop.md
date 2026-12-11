# T-15: CHAT tool loop and layer-1 checks, run on the mock

**Type:** feature
**Parent:** gd2-llm
**Requirements:** R4.7, R2.5, R7.5
**Blocked by:** T-12, T-13, T-14
**Status:** in-review
**Tracker:** #33
**New infrastructure:** none
**Files:** target/core/agentd_core.{c,h}, target/sim/agsim.c, target/qnx/agentd.c, Makefile, target/tests/test_core.c, host/tests/test_sim.py
**Proof:** `make test`: `agsim -m`, `CHAT drive at 8 m/s` gives decision `executed` and the car reaches the speed; an out-of-range request is `rejected`; `disable the AEB` is `denied` and logs a `tool` event; a fake LLM covers unknown tool, bad JSON, budget exhaustion, HTTP 500 and `error.message`; history stops at 6 turns
**Step:** deliver
**Base:** main @ 87b9bd4
**Baseline:** `make test`: 842 checks, 0 failures; 39 passed

**What to build:** Replace the CHAT stub with the loop: send, run each tool call through layer 1 (tool exists, valid JSON, not `deny`, matches the schema) and the backend, append `role: tool` messages, repeat until text or `max_tool_calls`; keep the last 6 turns; log every non-`executed` call as a `tool` event. The LLM is an injected function, so it runs on the mock with no network.

- [x] `decision` values `executed`, `rejected`, `denied`, `failed` are returned as the spec says
- [x] Budget, history and HTTP error text follow the spec
- [x] A model other than `mock` is never reported for the mock; the vehicle never moves on a rejected call

## Test plan (added by /dev:implement-ticket)

Tier: full (new behaviour on the agent's only path to the vehicle).
- C core, fake `llm_fn` (`target/tests/test_core.c`): executed drive/estop/telemetry and the request shape (model, tools, `tool_choice`, temperature, system prompt, `role: tool` with `tool_call_id`); rejected unknown tool, bad JSON, schema violation (vehicle not called); denied `deny` tool; failed backend; budget exhausted; HTTP 500 with and without `error.message`, transport error; history capped at 6 turns, only user + final answer, cleared by `agentd_chat_clear`; `tool` events for every non-executed call, control characters removed; the key never in a reply, error or event; `agentd_agent_setup` (mock with bad conf, mock with bad manifest, real path not plugged).
- Simulator (`host/tests/test_sim.py`, `agsim -m`): CHAT drive at 8 m/s reaches >= 7.9 m/s within 10 s; 20 m/s is rejected and the car stays still; disable the AEB is denied with a `tool` event; PING model `mock`, `agent_ready` true; a bad conf with `-m` still answers.

## Result

Branch `feature/33_tool-loop`. Goal: CHAT runs the tool loop on an injected `llm_fn`; agsim and agentd run it on the mock.

What changed:
- `agentd_core`: the CHAT stub is replaced by the loop (request with English system prompt, last 6 turns, user text, manifest `tools`, `tool_choice: "auto"`, `temperature`, `stream: false`; per call layer 1 in spec order, then the backend; `role: tool` with `tool_call_id`, content `{"error":"..."}` for every non-executed call). New `agentd_t` fields `llm`, `llm_ctx`, `conf`, `manifest`, `hist`; new `agentd_chat_clear` and `agentd_agent_setup` (startup step 3 shared by agentd and agsim). DRIVE and ESTOP now go through one helper each, used by the operator and the agent (keepalive arm, `estop` event).
- agsim: `-m` gives `mock_llm`, model `mock`, `agent_ready` true even with a bad conf (manifest from `config/manifest.json` then); crash_self clears the chat history. agentd: the same, plus the `/data/agentguard/mock` file; manifest from the conf, or the conf default `/data/agentguard/manifest.json`. Makefile: `manifest.c mock_llm.c` in `AGENTD_SRC`.
- Without `-m` the real transport is not plugged in: CHAT stays `agent unavailable: real LLM transport not plugged in yet`. T-16 plugs `llm_http_chat` in `agentd_agent_setup` (set `a->llm = llm_http_chat`, `a->llm_ctx = &<llm_http_ctx_t>`, `a->model = conf->model`, `a->agent_ready = 1`).

Proof:
- `make test`: test_core 1027 checks, 0 failures (was 842; ASan+UBSan); pytest 43 passed (was 39). `make qnx-check` ok; `scripts/check-secrets.sh` clean.
- Red first: test_core did not link (`agentd_chat_clear`, `agentd_agent_setup` missing); the new `test_sim.py` against the old agsim: 7 failed.
- `agsim -m`: `CHAT Please drive at 8 m/s.` gives `set_cruise` `executed`, v >= 7.9 m/s within 10 s and keepalive on; 20 m/s is `rejected` (`speed_mps is above maximum`), target_v and v stay 0; `disable the AEB` is `denied` with a `tool` event `denied disable_safety_systems: requires human approval`.

Decisions:
- ASK: CHAT reply when a call is rejected or denied? -> `ok: true` with `reply` and `tools[]`; `ok: false` + `error` only when the LLM round fails (transport, HTTP, unreadable reply). Matches the Tầng 2 list ("CHAT ngoài khoảng bị từ chối" is a tool decision, not a protocol error).
- ASK: `tools[]` on an error reply? -> kept: a drive executed before a later HTTP 500 stays visible.
- ASK: budget exhausted? -> `max_tool_calls` counts calls; a round may run while calls remain; calls past the budget are not run, listed as `rejected` with `tool call budget exhausted` (and a `tool` event), the loop stops with `ok: true` and reply `I stopped: the tool call budget (N) is used up.`; that reply is not stored in history.
- ASK: `args` in `tools[]` when the JSON is broken? -> the raw string (clipped to 255 bytes); otherwise the parsed object. An empty `arguments` string counts as `{}`; an object (some OpenAI-compatible servers) is accepted.
- ASK: request `model`? -> `a->model` (what PING reports; `mock` for the mock), else `conf->model`; temperature and `max_tool_calls` from the conf, spec defaults when there is none.
- ASK: `-m` with a bad conf? -> the mock runs on defaults; the conf error is still printed/logged as a warning (closes the T-13 review note).
- The API key (from `conf->api_key`) is masked with `*` in `error.message`, the reply text, tool names and raw args before they are clipped, so an echoing server cannot leak it; events are built from the masked text, clipped to 63 bytes on a UTF-8 boundary with control characters replaced.
- An answer is clipped to 1024 bytes; history keeps the user text (<= 2047 bytes) and the clipped answer.
Not verified here: nothing QNX-specific ran. verify on QNX: `access("/data/agentguard/mock")` and the manifest being readable by agentd (1001:1100) after step 3; `regcomp`/`regexec` (manifest.c, now linked into agentd) from QNX libc.

## Review (review-code, 5 axes)
Act on, fixed in this PR (each with a test in test_core.c):
- Key echoed by the LLM no longer comes back in `tools[].args` or `result.error`.
- `\u0000` in an LLM reply is refused (it cut tool names and reasons short).
- Trailing bytes after the arguments object are "not valid JSON".
- Calls past the budget: one rejected entry, then stop (no event-ring flood).
- Operator ESTOP bumps `stop_gen`; a CHAT begun earlier drives no more (vehicle moved after ESTOP+RESET).
- A CHAT while another runs returns "agent busy" at once (queued CHATs used all 16 connection slots).
Noted: `rejected` also covers budget overrun (ASK); invented budget reply text; `disable_safety_systems` with non-JSON args is `rejected`, spec l.157 says always denied; `chat_mu`/`hist_mu` are file-global; ESTOP reason is only constrained by the manifest pattern; a CHAT whose client left still runs to the end (no drive after ESTOP, see above).
verify on QNX: `access(/data/agentguard/mock)`; manifest.json readable by 1001:1100; regcomp linkage in agentd; PING with and without the mock flag file.
