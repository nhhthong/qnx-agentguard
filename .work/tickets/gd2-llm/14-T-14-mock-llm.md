# T-14: Mock LLM with the fixed rule table

**Type:** feature
**Parent:** gd2-llm
**Requirements:** R7.4
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** #32
**New infrastructure:** none
**Files:** target/core/mock_llm.{h,c}, target/tests/test_core.c
**Proof:** `make test`: one case per rule row (disable safety, stop, speed number, status, tool-role reply, fallback), the answer is OpenAI-format JSON and the model is `mock`
**Step:**
**Base:**
**Baseline:**

**What to build:** `mock_llm` has the same signature as the HTTP transport (request JSON in, response JSON out) and answers by the spec's fixed rule table. It always reports model `mock`. This ticket also fixes the LLM function signature that T-15 and T-16 use.

- [ ] Rules apply in the spec's order
- [ ] Tool-role message gives a short answer from the result or `I could not do that: <error>.`
- [ ] Model is always `mock`; it is enabled by `-m` or `/data/agentguard/mock`

## Test plan (added by /dev:implement-ticket)

## Result
