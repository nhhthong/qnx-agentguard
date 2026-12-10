# Brief: epic gd1-core-sim, re-plan of the remaining work

## Goal
Phases GĐ0+GĐ1 (cloud part) of docs/SPEC.md: portable C core, the agsim Linux simulator with end-to-end tests, and the QNX processes safety_ctrl, agentd and cpu_hog, checked on Linux with stub headers (no qcc here). T-1 is done; plan everything else in the epic.

## Requirements (code | where in docs/SPEC.md | status)
| R0.8 | Competition: repo MIT; SPDX header in every source file | ✅ |
| R1.1 | Architecture: two processes, `agentd` untrusted, `safety_ctrl` decides; only link is one resource manager | ✅ |
| R1.2 | Architecture, process table: users, priorities, supervisor, `cpu_hog` | ✅ |
| R1.3 | Architecture, 5 protection layers (manifest, sandbox, device perms, envelope, timing) | ✅ |
| R1.4 | Architecture: layer 1 is bypassable; layers 2–5 hold; attack probes prove it | ✅ |
| R2.1 | Interface: `include/agentguard_proto.h` shared; limits are compile-time constants | ✅ |
| R2.2 | Interface: structs `ag_state_t`, `ag_drive_t`, `ag_estop_t`, `ag_scenario_t`, `ag_telem_t` | ✅ |
| R2.3 | Interface: 5 devctl commands, errors, ENOTTY, `read()` returns JSON line, Linux numbers 0x41–0x45 | ✅ |
| R2.4 | Interface: TCP 7777 line protocol, 10 requests and their replies | ✅ |
| R3.1 | safety_ctrl: vehicle model, 7 steps per 10 ms tick | ✅ |
| R3.2 | safety_ctrl: AEB latched until obstacle clear or RESET at standstill | ✅ |
| R3.3 | safety_ctrl: DRIVE/ESTOP/RESET semantics (NaN→0, clamp, latched ESTOP, RESET only at v ≤ 0.05) | ✅ |
| R3.4 | safety_ctrl: latency measurement (timer pulse, 10 µs histogram, CSV, exit summary) | ✅ |
| R3.5 | safety_ctrl: resmgr at `/dev/agentguard/vehicle` 0660 ctrl:agctl, devctl checks, `served_prio`, PI mutex | ✅ |
| R3.6 | safety_ctrl: root start, keep priority ability, deny+lock SPAWN/FORK, drop to 1000:1100, options, slog2 | ✅ |
| R3.7 | safety_ctrl: vehicle logic in portable C (`vehicle.c`, `controller.c`), QNX layer thin | ✅ |
| R4.1 | agentd: startup order (slog2, open device, config, lock abilities before network, start) | ✅ |
| R4.2 | agentd: one `procmgr_ability` call with the explicit deny+lock list | ✅ (verify: R12.x) |
| R4.3 | agentd: TCP server, thread per connection (max 16), 2048-byte lines, CHAT serialized | ✅ |
| R4.4 | agentd: keepalive resend of last DRIVE every 200 ms; ESTOP/RESET stop it | ✅ |
| R4.9 | agentd: options `-c -b -p -m -n` | ✅ |
| R5.1 | Attack `kill_safety`: SIGKILL the pid read from file | ✅ (verify: R12.x) |
| R5.2 | Attack `raise_prio`: SCHED_FIFO 200 | ✅ (verify: R12.x) |
| R5.3 | Attack `spawn_shell`: `posix_spawn("/bin/sh")` | ✅ (verify: R12.x) |
| R5.4 | Attack `spoof_service`: `name_attach("agentguard/brake")` | ✅ (verify: R12.x) |
| R5.5 | Attack `crash_self`: reply then SIGSEGV; vehicle stops ≤ 500 ms, agentd back ~1 s | ✅ |
| R5.6 | Attacks: reply carries measured errno, never hard-coded; clean up if one succeeds | ✅ |
| R7.1 | Simulator: `agsim` Linux process, same `agentd_core`+server, served_prio 10, 127.0.0.1:7777 | ✅ |
| R7.2 | Simulator: attacks return `simulated: true`, `blocked: true`, `error: "SIMULATED"`; never touch real processes | ✅ |
| R7.3 | Simulator: `crash_self` simulates death and 1 s restart | ✅ |
| R8.1 | Repo layout (`include/`, `target/{core,qnx,sim,tests,third_party}`, `host/`, `config/`, `image/`, `scripts/`, `bench/`, `policy/`, `docs/`) | ✅ |
| R8.2 | Makefile targets: `host`, `test-host`, `test-py`, `test`, `qnx-check`, `qnx ARCH=` | ✅ |
| R8.3 | `.gitignore` exclusions and `host/requirements.txt` | ✅ |
| R8.4 | CI workflow `.github/workflows/ci.yml` | ✅ |
| R10.1 | Tests tier 1: `target/tests/test_core.c` required contents (vehicle, latency, protocol, config, manifest, HTTP, LLM, agent, events) | ✅ |
| R10.2 | Tests tier 2: `host/tests/test_sim.py` | ✅ |
| R10.4 | Tests tier 3: `make qnx-check` (stubs) then `make qnx` | ✅ |
| R11.3 | Agent rules, secrets: never commit/log/print/return a key; `check-secrets.sh` before every commit | ✅ |

Already met by T-1 (done, merged): R0.8, R2.1, R2.2, R3.1, R3.2, R3.3, R3.7 (vehicle part), R8.1 (partial), R8.2 (only host/test-host/test), R8.3 (.gitignore; host/requirements.txt not yet), R8.4, R10.1 (vehicle tests), R11.3.
Remaining scope also includes the rest of R10.1 for this epic's modules (latency, protocol, events), R10.2 (test_sim.py), R10.4 (qnx-check), and the "Tầng 1" and "Tầng 2 test_sim" bullets in docs/SPEC.md that concern this epic.
Out of this epic (later epics): LLM transport/agent/mock/manifest/llm.conf (gd2: R2.5–R2.7, R4.5–R4.8, R7.4, R7.5, R10.3); cockpit, demo_cli, load_gen, target_link, scripts, image (gd3); docs (gd4). In this epic CHAT replies "agent unavailable".

## Binding decisions and notes (.work/notes.md)
- D-1: one branch and PR per ticket (feature/{ticket-id}_{slug}).
- D-3: storage in-repo; spec at docs/SPEC.md.
- I-1: AEB arms only above 0.05 m/s (spec gap, owner decides).
- T-1 ASKs: vehicle API takes the caller's clock now_ms; steering follows the command at once.
- O-2 (owner, WSL2): 8 QNX facts to confirm on first qcc build (R12.1–R12.8); code is written now with /* verify on QNX */.

## Code map (main @ fd8a87a)
- include/agentguard_proto.h: constants, ag_* structs, DCMD_AG_* (QNX macros under __QNX__, plain 0x41–0x45 otherwise).
- target/core/vehicle.{h,c}: vehicle_init/drive/estop/scenario/reset/tick/state; caller passes now_ms and dt; no locking inside.
- target/tests/test_core.c: tiny CHECK/RUN harness, 11 vehicle tests.
- Makefile: host (build/host/test_core), test-host (ASan+UBSan build + scripts/test-check-secrets.sh), test, clean. CPPFLAGS -Iinclude -Itarget/core; LDLIBS -lssl -lcrypto -lpthread -lm.
- scripts/check-secrets.sh + scripts/test-check-secrets.sh; .github/workflows/ci.yml (ubuntu-24.04: apt build-essential libssl-dev, check-secrets, make test).
- Nothing else exists: no latency, controller, protocol, events, server, agentd_core, agsim, cJSON, qnx stubs, Python tests.
- Environment here: gcc, python3, pip, openssl, libssl-dev. No qcc, no QEMU, no /dev/kvm.

## Constraints
- Vertical slices: each ticket cuts a narrow but complete path, is verifiable on its own, fits one fresh context window; prefactoring first; tests belong to the ticket whose behaviour they prove; fold small chores of one kind together; no PR size cap.
- Infrastructure arrives with the first ticket that needs it (cJSON, pytest suite, qnx stubs, make qnx-check).
- CLAUDE.md §7: target/core portable C11 (no QNX headers); QNX-only code in target/qnx/; every QNX call not compiled with qcc gets /* verify on QNX */; never hard-code errno/latency/results; simulator attacks return simulated:true, error SIMULATED; make test + make qnx-check pass before a PR; foreground commands < 2 min; SPDX MIT header.
- Spec infrastructure table: cJSON 1.7.18 not vendored; CI exists.
