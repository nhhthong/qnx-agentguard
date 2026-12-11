# Compare: gd2-llm (rubric written before the drafts)

Grade each draft 0-2 per criterion:
- Coverage: every requirement R2.5-R2.7, R4.5-R4.8, R7.4, R7.5, R10.3 has a ticket whose Proof shows it done.
- Grounding: fewest assumptions with no source in the brief.
- Risk first: the riskiest unknown (TLS client + deadline + chunked parsing, the tool loop contract) sits in the first tickets.
- Slices: each ticket verifiable alone on Linux without the real key, one session.
- Reuse: builds on `chat_reply`, `agentd_t`, events, agsim and `test_sim.py` instead of rebuilding.
- Secrets: R4.8 is proven by a test, not claimed.

## Result
Scores (0-2: coverage, grounding, risk first, slices, reuse, secrets): forward 2,1,1,1,2,1 = 8; backward 2,2,2,2,2,2 = 12. Base: backward (6 tickets; forward has 9 and a throwaway spike).
Counts: Both 6 (manifest, conf, loop, transport, test_tls, QNX wiring/docs), Forward only 2 (F1 spike, F4 mock), Backward only 1 (probe binary + `test_transport.py` inside the transport ticket), Order conflict 1.
- Forward only F1 (TLS spike): dropped; T-11 carries the risk first with a real proof, so the spike's findings are not lost in `/tmp`.
- Forward only F4 (mock LLM): kept as T-14; backward folded it into the loop ticket, which made that ticket too large; the mock has its own unit proof and fixes the LLM function signature.
- Order conflict: forward blocked the transport on the loop (F7 on F5); backward has none. Kept backward: T-11 needs nothing from the loop.
- Forward F9 (README mock wording) merged into T-17.
Mapping: B1=T-11, B2=T-12, B3=T-13, B4=T-14+T-15, B5=T-16, B6=T-17.
Open points: none new (R2.5 is documentation plus the `decision` values).
Risks: T-11 (TLS, deadline, chunked parsing; watch the stall and the 0-bytes-on-failure proofs); T-16 (key leaks in logs or replies; the test checks log, events and reply); T-17 (qcc TLS link unproven, owner verifies).
Two-way: ran.
