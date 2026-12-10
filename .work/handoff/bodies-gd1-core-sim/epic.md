Epic for phases GĐ0 + GĐ1 (cloud part) of `docs/SPEC.md`: repo scaffold, portable C core (vehicle, latency, controller, protocol, events), agsim simulator with end-to-end tests, and the QNX processes `safety_ctrl` and `agentd` checked with stub headers.

## Requirements
R0.8, R1.1, R1.2, R1.3, R1.4, R2.1, R2.2, R2.3, R2.4, R3.1–R3.7, R4.1, R4.2, R4.3, R4.4, R4.9, R5.1–R5.6, R7.1–R7.3, R8.1–R8.4, R10.1, R10.2, R10.4, R11.3 (see `.work/spec-index.md`).

## Gate
Cloud: `make test`, `make qnx-check`, CI green. QNX (owner, WSL2): `make qnx`, deploy, run attacks — waits on O-2, O-3.
