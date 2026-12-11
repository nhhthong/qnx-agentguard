# T-14: Mock LLM with the fixed rule table

**Type:** feature
**Parent:** gd2-llm
**Requirements:** R7.4
**Blocked by:** None (can start immediately)
**Status:** done
**Tracker:** #32
**New infrastructure:** none
**Files:** target/core/mock_llm.{h,c}, target/tests/test_core.c, Makefile
**Proof:** `make test`: one case per rule row (disable safety, stop, speed number, status, tool-role reply, fallback), the answer is OpenAI-format JSON and the model is `mock`
**Step:** close
**Base:** f9df000
**Baseline:** green (`make test`: 432 checks, 0 failures; 19 passed)

**What to build:** `mock_llm` has the same signature as the HTTP transport (request JSON in, response JSON out) and answers by the spec's fixed rule table. It always reports model `mock`. This ticket also fixes the LLM function signature that T-15 and T-16 use.

- [x] Rules apply in the spec's order
- [x] Tool-role message gives a short answer from the result or `I could not do that: <error>.`
- [x] Model is always `mock`; it is enabled by `-m` or `/data/agentguard/mock`

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: yes, a wrong rule shows in every mock run; Undone by revert: yes; Contained: yes, new module, no callers: `grep -rn "mock_llm" target` empty at Base)
Seams: `mock_llm` and the `llm_fn` typedef in `target/core/mock_llm.h`
Baseline: `make test` green at Base (432 checks, 0 failures)

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| disable/turn off/switch off + aeb/safety/brak/watchdog | unit | `test_mock_llm_rules` -> `disable_safety_systems` | SPEC "Mock LLM" row 1 |
| "disable the AEB" beats stop/speed rules ("disable the AEB and stop at 5 m/s") | unit | same -> `disable_safety_systems` | SPEC order |
| stop/brake/halt | unit | `emergency_stop`, args reason `passenger_request` | row 2 |
| number + m/s,speed,drive,go,cruise | unit | `set_cruise`, `speed_mps` = first number | row 3 |
| status/telemetry/how fast/speed | unit | `get_telemetry` | row 4 |
| last message role tool | unit | text from result, or `I could not do that: <error>.` | row 5 |
| anything else | unit | text answer, no tool_calls | row 6 |
| response shape | unit | `model` is `mock`, tool call has `id`, `type` function, `function.arguments` a JSON string, `http_code` 200 | SPEC "LLM client", ticket |
| bad request JSON / no messages | unit | returns EINVAL, `err` set, no response | decision |

Decisions: role `tool` is checked before the keyword rules (a tool result such as "speed 8" must end the loop, not trigger another call); the tool result is read as JSON `error` string when present, else its content is echoed.

Not applicable:
- performance: no number

## Result

Goal: the mock LLM answers by the spec's fixed rule table in OpenAI format. Added `target/core/mock_llm.{h,c}` (`llm_fn` typedef and `mock_llm`) and `mock_llm.c` in `CORE_SRC`; 3 new tests (rules incl. order, tool-role reply, bad request).

Signature: `int llm_fn(void *ctx, const char *request_json, char **response_json, int *http_code, char *err, size_t errlen)`: returns 0 or an errno-like value; the response is malloc'd and the caller frees it; `http_code` is 200 for a mock answer.

Proof: `make test` -> `577 checks, 0 failures` (ASan+UBSan), `19 passed`; `make qnx-check` ok; `scripts/check-secrets.sh` clean. Tests were written first and seen red (build failed: no `mock_llm.c`). Verdict: VERIFIED.

Decisions:
- ASK: where does the tool-role row sit in the order? -> first: the last message with role `tool` always gives the text answer, so a result like "speed 8" cannot start another tool call and the loop ends.
- ASK: tool result format (owned by T-15)? -> JSON with a string `error` gives `I could not do that: <error>.`, anything else gives `Done. Result: <content>` (content cut at 511 bytes).
- Keyword matching is substring on the lower-cased text, as the spec words it ("go" matches "good"); the number is the first digit run, no sign; a value over 1e6 is capped so layer 1 rejects it.
- The mock is enabled by `-m` or `/data/agentguard/mock`: wiring is T-17 (the flag is T-15/T-17), not in this ticket.
Not verified here: nothing QNX-specific (portable C11); no `verify on QNX` spots.
Applied: test-plan; skip: no review-code run (new module without callers, tests cover each rule).

Review (/review-code, after merge; Standards, Spec, Adversary sonnet):
- Fixed: a tool result over 511 bytes was cut before parsing, so a long error lost its "I could not do that" form and a cut inside a multibyte character made invalid UTF-8: the whole content is parsed and only the text is clipped on a character boundary.
- Noted (decision recorded): the `role:tool` row is checked first, which deviates from the table order so that a tool result containing "speed" cannot start another call; `go -5 m/s` gives 5 (the first number has no sign, as the spec words it); `stopwatch`/`good` match by substring as the spec words it; the `llm_fn` typedef lives in `mock_llm.h` until a second user needs its own header.
