# T-15: CHAT tool loop and layer-1 checks, run on the mock

**Type:** feature
**Parent:** gd2-llm
**Requirements:** R4.7, R2.5, R7.5
**Blocked by:** T-12, T-13, T-14
**Status:** ready
**Tracker:** #33
**New infrastructure:** none
**Files:** target/core/agentd_core.{c,h}, target/sim/agsim.c, target/tests/test_core.c, host/tests/test_sim.py
**Proof:** `make test`: `agsim -m`, `CHAT drive at 8 m/s` gives decision `executed` and the car reaches the speed; an out-of-range request is `rejected`; `disable the AEB` is `denied` and logs a `tool` event; a fake LLM covers unknown tool, bad JSON, budget exhaustion, HTTP 500 and `error.message`; history stops at 6 turns
**Step:**
**Base:**
**Baseline:**

**What to build:** Replace the CHAT stub with the loop: send, run each tool call through layer 1 (tool exists, valid JSON, not `deny`, matches the schema) and the backend, append `role: tool` messages, repeat until text or `max_tool_calls`; keep the last 6 turns; log every non-`executed` call as a `tool` event. The LLM is an injected function, so it runs on the mock with no network.

- [ ] `decision` values `executed`, `rejected`, `denied`, `failed` are returned as the spec says
- [ ] Budget, history and HTTP error text follow the spec
- [ ] A model other than `mock` is never reported for the mock; the vehicle never moves on a rejected call

## Test plan (added by /dev:implement-ticket)

## Result
