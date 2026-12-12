# QNX AgentGuard

## Overview

An LLM agent that runs natively on QNX 8.0 and drives a simulated vehicle controller without ever
being trusted: **the LLM proposes, QNX decides**. The agent (`agentd`) and the controller
(`safety_ctrl`) are separate processes; the controller clamps every command, AEB overrides the agent,
and the kernel refuses the agent's attempts to kill the controller, raise its priority, start a shell
or spoof the brake service.

A tool-calling agent can be prompt-injected, can hallucinate and can crash. The QNX microkernel turns
each of those into a fault that is isolated, measured and logged. How the pieces fit is in
[docs/architecture.md](docs/architecture.md); the full design is in [docs/SPEC.md](docs/SPEC.md)
(Vietnamese).

Independent hackathon project; not affiliated with or endorsed by BlackBerry QNX.

## Quick start

On Linux, without QNX, the simulator `agsim` runs the same agent core over TCP 7777. It isolates
nothing; it is for development and tests only.

```sh
scripts/setup-host.sh             # Python venv with the host tools' requirements
make test                         # C core unit tests (ASan/UBSan) and host Python tests
make qnx-check                    # syntax-check QNX code against stubs, verify-on-QNX tags, agentd link check
build/host/agsim -m &             # simulator with the mock LLM on 127.0.0.1:7777
.venv/bin/python host/cockpit.py  # browser cockpit at http://localhost:8080
.venv/bin/python host/demo_cli.py --act 1 --no-llm   # the same screen 1 from a terminal
```

A step-by-step lab for both, with what to look for at each step, is in
[docs/codelab.md](docs/codelab.md).

On QNX (QNX SDP 8.0 sourced, QEMU x86_64 target):

```sh
make qnx ARCH=x86_64              # real build (x86_64; aarch64le is build-only)
scripts/build-image.sh            # QEMU image with mkqnximage
scripts/run-qemu-user.sh          # start the target, TCP 7777 forwarded to 127.0.0.1
scripts/deploy.sh                 # make qnx, copy to /data/agentguard, run start.sh
```

The LLM is any OpenAI-compatible API, set in `/data/agentguard/llm.conf` (`base_url`, `model`,
`api_key_file`); `scripts/put-key.sh` reads the key with echo off and stores it on the target
with mode 0400. Only DeepSeek has been tested.

### Mock LLM

`target/core/mock_llm.c` is a fixed-rule stand-in with the same interface as the HTTP transport. It
is **not an LLM**. It is used for tests, offline work and as a fallback (start `agentd -m`, or
`touch /data/agentguard/mock` on the target), and it always reports model `mock`. Any video or
submission that uses the mock says so.

## Evidence of QNX use

Each QNX mechanism, the file that uses it, and the script that shows it on the QNX target.
`scripts/test-target.sh` and `scripts/test-attacks.sh` refuse a target whose `PING` does not say
platform `qnx`, so simulator output never counts; `scripts/run-bench.sh` runs `bench.sh` on the
target over ssh.

| Mechanism | Used in | Shown by |
| --- | --- | --- |
| Resource manager `/dev/agentguard/vehicle` (`resmgr_attach`, mode 0660, group agctl): the agent's only way to the vehicle | `target/qnx/safety_ctrl.c` | `scripts/test-target.sh` (device permissions, one read) |
| `devctl()` commands from the agent | `target/qnx/agentd.c` | `scripts/test-target.sh` (demo screens) |
| Control loop at `SCHED_FIFO` 80, driven by a 10 ms timer pulse on a private channel | `target/qnx/safety_ctrl.c` | `scripts/run-bench.sh` (R1, R2, R4) |
| Message-driven priority: the controller serves an agent request at the agent's priority (10) | `target/qnx/safety_ctrl.c` | `scripts/test-target.sh` (served priority in the demo screens) |
| `procmgr_ability` deny and lock: `agentd` loses SPAWN, FORK, PUBLIC_CHANNEL, PATHSPACE, SIGNAL, PRIORITY, SPAWN_SETUID, SPAWN_SETGID, SETUID, SETGID; `safety_ctrl` loses SPAWN and FORK | `target/qnx/agentd.c`, `target/qnx/safety_ctrl.c` | `scripts/test-attacks.sh` (the 4 attacks and their errno) |
| Separate users: `safety_ctrl` as ctrl (1000:1100), `agentd` as agent (1001:1100) | `target/qnx/safety_ctrl.c`, `image/target/start.sh`, `image/local/snippets/` (users and group) | `scripts/test-target.sh` (processes with user and priority) |
| `name_attach` refused for the spoofed brake service | `target/qnx/agentd.c` | `scripts/test-attacks.sh` |
| Watchdog in the controller, supervisor loop that restarts `agentd` | `target/core/vehicle.c`, `image/target/start.sh` | `scripts/test-target.sh` (`crash_self`, supervisor.log) |
| CPU load at `SCHED_FIFO` 50 for the bench | `target/qnx/cpu_hog.c` | `scripts/run-bench.sh` (R2) |

Lines marked `verify on QNX` in the code are calls whose QNX behaviour is still to be confirmed on
the target; `scripts/check-verify-tags.sh` checks that every QNX call carries one.

## Results

Filled only from `bench/results/` and `output/` measured on QNX. The runs measure this project's own
software (the tick lateness and deadline misses of `safety_ctrl`), not the performance of QNX.

| Run | Control loop | Load | p50 | p99 | max | misses > 2 ms |
| --- | --- | --- | --- | --- | --- | --- |
| R1 | FIFO 80 | none | pending | pending | pending | pending |
| R2 | FIFO 80 | `cpu_hog` FIFO 50 | pending | pending | pending | pending |
| R4 | FIFO 80 | 200 agent requests/s | pending | pending | pending | pending |

| Attack | Blocked | errno on QNX |
| --- | --- | --- |
| `kill_safety` | pending | pending |
| `raise_prio` | pending | pending |
| `spawn_shell` | pending | pending |
| `spoof_service` | pending | pending |

| Agent crash (`crash_self`) | Result |
| --- | --- |
| Vehicle stopped within 500 ms | pending |
| `agentd` back (ms) | pending |

## Threat model

![Two QNX processes, one device, five protection layers](docs/images/architecture.svg)

| Risk from the agent | What stops it | QNX mechanism or design |
| --- | --- | --- |
| Dangerous command (40 m/s, 90° steering) | The controller clamps the value | Safety envelope in `safety_ctrl`, a separate process from the agent |
| Obstacle ahead but the agent still asks for speed | AEB overrides | 10 ms control loop at `SCHED_FIFO` 80 |
| The agent spams requests | The control loop is not delayed | Message-driven priority: a request runs at the agent's priority (10) |
| The agent is taken over: kill the controller, raise priority, start a shell, spoof the brake service | The kernel returns an error | Own user, `procmgr` abilities denied and locked |
| The agent crashes | The vehicle stops within 500 ms and the agent restarts | Watchdog in the controller, supervisor loop |
| A tool outside the agent's rights | Refused before it runs | Capability manifest and JSON Schema check of the arguments |

Five layers stand between the LLM and the vehicle: 1 the manifest (in `agentd`), 2 the process
sandbox (kernel), 3 device permissions (resource manager), 4 the envelope (`safety_ctrl`), 5 timing
(FIFO 80, priority inheritance, watchdog). Layer 1 runs inside the agent, so a compromised agent can
skip it; layers 2 to 5 still hold, and the attack probes exist to show that.

## Limitations

- TCP port 7777 has no authentication; QEMU forwards it to 127.0.0.1 only.
- The API key lives in `agentd`'s memory: the sandbox limits what the agent can do to the vehicle,
  not what a compromised `agentd` can do with the LLM account.
- Layer 1 (the capability manifest) runs inside the agent process, so a compromised agent can skip
  it; layers 2 to 5 still hold.
- The keepalive does not detect an agent that hangs inside an LLM call.
- The vehicle is a 1-D model; aarch64le is build-only; the simulator (`agsim`) isolates nothing and
  marks its attacks `"simulated": true`.

## License

MIT, see [LICENSE](LICENSE).
