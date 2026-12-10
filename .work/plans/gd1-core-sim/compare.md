# Compare: gd1-core-sim re-plan

## Rubric (written before either draft)
Score each 0–2:
- Coverage: every remaining requirement has a ticket whose Proof shows it done.
- Grounding: fewest assumptions with no source in the brief.
- Risk first: the riskiest unknown (QNX code without qcc; resmgr/abilities; TCP server + keepalive concurrency) sits in the first tickets.
- Slices: each ticket verifiable alone, fits one session.
- Reuse: builds on vehicle.{h,c}, the test harness and the Makefile instead of rebuilding.
- Proof honesty (epic-specific): no Proof claims QNX behaviour that cannot be checked here; QNX tickets prove with make qnx-check and a verify-on-QNX list.

## Scores
| Criterion | Forward (opus) | Backward (sonnet) |
|---|---|---|
| Coverage | 2 | 2 |
| Grounding | 2 (cJSON fetch assumed; checked: v1.7.18 reachable) | 1 (ring 256 vs spec 128; stubs at target/qnx/stubs vs spec target/tests/qnx_stubs; no cJSON vs spec third_party/cJSON) |
| Risk first | 1 (stubs ticket unblocked but numbered 7th) | 1 (QNX after sim) |
| Slices | 2 (tracer bullet PING/TELEM, then widen) | 1 (B1–B4 are horizontal layers with no runnable path until B5) |
| Reuse | 2 | 2 |
| Proof honesty | 2 | 2 |
| **Total** | **11** | **9** |

Base: forward.

## Rows (matched by requirement and proof)
- Both (9 of 9 forward, 9 of 9 backward): latency/controller (F1 ~ B1+B3), protocol+server+agsim (F2–F5 ~ B2+B4+B5), sim attacks (F6 = B6), QNX stubs (F7 ~ B7/B9), safety_ctrl (F8 = B7), agentd (F9 = B8). Grouping differs, coverage agrees.
- Backward only, kept:
  - devctl request validation (length/permission/range → EBADMSG/EPERM/EINVAL/EBUSY/ENOTTY) as a portable function in target/core, unit-tested on Linux; folded into the safety_ctrl ticket.
  - keepalive period as a parameter so unit tests do not sleep (also in forward as "injected clock").
  - a grep check in the sim attack tests that sim sources call no real kill/posix_spawn/name_attach.
- Backward only, dropped: R8.1 placeholder directories (B9): each folder arrives with its first file (forward assumption); minimal `config/sim.conf` (B5): sim.conf holds manifest/key paths, gd2.
- Forward only, kept: cpu_hog with the stubs ticket (gives the stubs real code to check).
- Order conflict: QNX stubs. Forward: no blockers; backward: after controller. Kept forward's edge (stubs need nothing) and moved it first (riskiest unknown: whether the stub approach holds).

## Assumption conflicts → decisions
- cJSON now or in gd2 → D-4: vendor cJSON 1.7.18 in the agsim tracer ticket (spec names it; escaping of event/reply strings; gd2 reuses it for parsing). Fetch checked reachable.
- Event ring size → 128 (SPEC "events.{h,c} ring buffer 128 sự kiện"); backward's 256 dropped.
- Stub path → `target/tests/qnx_stubs/` (SPEC repo layout).

## Changes to the published tickets
- T-2 #4 latency + controller: unchanged scope; now also blocks nothing QNX-side except T-3.
- T-3 #5 safety_ctrl: + portable devctl validation; blocked by T-2, T-5, T-8 (was T-2).
- T-4 #6 repurposed: event ring + EVENTS (protocol parsing moved to T-5/T-9); blocked by T-9.
- T-5 #7 repurposed: agsim tracer — cJSON, proto_line, agentd_core, server, agsim, pytest with PING/TELEM; blocked by T-2.
- T-6 #8 sim attacks: blocked by T-4, T-10 (was T-5).
- T-7 #9 agentd: blocked by T-6, T-8 (was T-3, T-6); cpu_hog moved to T-8.
- New T-8: QNX stubs, make qnx-check, make qnx, cpu_hog; no blockers; first.
- New T-9: vehicle commands DRIVE/ESTOP/SCENARIO/RESET + CHAT stub over TCP; blocked by T-5.
- New T-10: keepalive 5 Hz; blocked by T-9.

## Risks
- T-8: stubs drift from real QNX 8 headers → every call marked `verify on QNX`; owner's first qcc build (O-2).
- T-5: server thread/connection limits and pytest port handling; watch flakiness, keep `make test` < 2 min.
- T-10: timing-based test (hold > 1.5 s) can flake on a loaded runner; unit test uses the injected period.
- T-3: resmgr reply paths (`_RESMGR_NOREPLY`, offsets) unverifiable here.
