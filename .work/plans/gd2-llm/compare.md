# Compare: gd2-llm (rubric written before the drafts)

Grade each draft 0-2 per criterion:
- Coverage: every requirement R2.5-R2.7, R4.5-R4.8, R7.4, R7.5, R10.3 has a ticket whose Proof shows it done.
- Grounding: fewest assumptions with no source in the brief.
- Risk first: the riskiest unknown (TLS client + deadline + chunked parsing, the tool loop contract) sits in the first tickets.
- Slices: each ticket verifiable alone on Linux without the real key, one session.
- Reuse: builds on `chat_reply`, `agentd_t`, events, agsim and `test_sim.py` instead of rebuilding.
- Secrets: R4.8 is proven by a test, not claimed.
