# Compare: gd1-core-sim re-plan

## Rubric (written before either draft)
Score each 0–2:
- Coverage: every remaining requirement has a ticket whose Proof shows it done.
- Grounding: fewest assumptions with no source in the brief.
- Risk first: the riskiest unknown (QNX code without qcc; resmgr/abilities; TCP server + keepalive concurrency) sits in the first tickets.
- Slices: each ticket verifiable alone, fits one session.
- Reuse: builds on vehicle.{h,c}, the test harness and the Makefile instead of rebuilding.
- Proof honesty (epic-specific): no Proof claims QNX behaviour that cannot be checked here; QNX tickets prove with make qnx-check and a verify-on-QNX list.
