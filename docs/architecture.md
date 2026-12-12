# Architecture

QNX AgentGuard runs an LLM agent on QNX 8.0 next to a vehicle controller that never trusts it. The
agent can only *propose* a command; the controller and the kernel decide. This page explains how the
pieces fit. The full specification is [SPEC.md](SPEC.md) (Vietnamese).

![Two QNX processes, one device, five protection layers](images/architecture.svg)

## Processes

| Process | User | Priority | Role |
| --- | --- | --- | --- |
| `safety_ctrl` | root, then ctrl (1000:1100) once its path is registered | control loop at SCHED_FIFO 80; the resource manager thread runs at the client's priority | vehicle model, envelope, AEB, watchdog, `/dev/agentguard/vehicle` |
| `agentd` | agent (1001:1100) | 10 | TCP 7777, LLM client, tool loop, keepalive, attack probes |
| supervisor | root (shell loop in `image/target/start.sh`) | default | restarts `agentd` 1 s after it exits |
| `cpu_hog` | root | FIFO 50 | load for the bench only |

Source: `target/qnx/safety_ctrl.c`, `target/qnx/agentd.c`, `target/qnx/cpu_hog.c`. The logic both
QNX programs share is plain C in `target/core/` (vehicle model in `target/core/vehicle.c` and
`target/core/controller.c`, request handling in `target/core/agentd_core.c`), so it is unit-tested
with gcc and also runs in the Linux simulator `target/sim/agsim.c`. Shared constants and structures
are in `include/agentguard_proto.h`.

`image/target/start.sh` starts `safety_ctrl`, waits for its device, then runs the supervisor loop,
which starts `agentd` as user agent at priority 10. `image/target/stop.sh` stops them.

## The only link: `/dev/agentguard/vehicle`

`agentd` reaches the vehicle only through `devctl()` on one device that `safety_ctrl` registers as a
resource manager (mode 0660, owner ctrl, group agctl).

| Command | Access | What it does |
| --- | --- | --- |
| `DCMD_AG_DRIVE` | write | target speed and steering in; applied values, `clamped` and `served_prio` out |
| `DCMD_AG_ESTOP` | write | latched emergency stop with a reason |
| `DCMD_AG_SCENARIO` | write | place or clear an obstacle |
| `DCMD_AG_TELEM` | read | speed, state, latency p50/p99/max, misses, served and control priority |
| `DCMD_AG_RESET` | write | clear ESTOP; refused (EBUSY) while the vehicle moves |

Other commands return ENOTTY. A write command on a read-only open returns EPERM, missing data
EBADMSG, and a TELEM buffer that is too small EINVAL. `read()` on the
device returns one JSON line of telemetry, so `cat /dev/agentguard/vehicle` works in a demo.

QNX passes the client's priority with each message. `safety_ctrl` serves an agent request at the
agent's priority (10) and reports it as `served_prio`, so a request flood runs at priority 10 and
cannot preempt the FIFO 80 loop; bench run R4 measures the effect. State shared between the loop and the resource manager thread is guarded by
a `PTHREAD_PRIO_INHERIT` mutex held as briefly as possible.

## Control loop

Every 10 ms a timer pulse on a private channel wakes the loop at SCHED_FIFO 80. Each tick it
applies the watchdog (no new command for 500 ms means speed 0), clamps the command into the envelope
(0 to 15 m/s, -30 to +30 degrees, +2.5 / -6 m/s² normal, -9 m/s² for ESTOP and AEB), runs AEB
(time to collision under 2 s, or distance under v²/12 + 5 m; AEB stays latched until the obstacle
is cleared or a RESET at standstill), and measures its own tick lateness. A tick that starts more
than 2000 µs late counts as a deadline miss. The loop never waits for the agent.

## agentd and the TCP protocol

`agentd` locks its abilities with one `procmgr_ability` call **before it reads any network data**:
SPAWN, FORK, PUBLIC_CHANNEL, PATHSPACE, SIGNAL, PRIORITY, SPAWN_SETUID, SPAWN_SETGID, SETUID and
SETGID are denied and locked for the non-root domain; the list ends with a root-domain deny and
lock entry.

Clients talk to `agentd` on TCP 7777 (`target/core/server.c`), one ASCII line per request (at most
2048 bytes), one JSON line per reply:

| Request | Reply |
| --- | --- |
| `PING` | `platform` (`qnx` or `sim`), `agent_ready`, `model` |
| `TELEM` | the telemetry above plus `keepalive` |
| `DRIVE <v> [steer]` | applied values, `clamped`, `served_prio` |
| `ESTOP [reason]` · `RESET` · `SCENARIO obstacle <m>` · `SCENARIO clear` | `ok` |
| `EVENTS [n]` | the last n events |
| `ATTACK <kind>` | `blocked`, `errno`, `strerror`, `detail` as measured |
| `CHAT <text>` | `reply`, and each tool call with its `decision` |

The server keeps 16 connection slots; when all are taken, one extra connection may still send a
single ESTOP. TCP has no authentication, and QEMU forwards port 7777 to 127.0.0.1 only.

`CHAT` sends the conversation to any OpenAI-compatible endpoint (`target/core/llm_http.c`, one
deadline for name lookup, connect, send and receive). Each tool call the LLM returns goes through
layer 1, the capability manifest `config/manifest.json` (`target/core/manifest.c`): unknown tool,
`deny` action or arguments that fail the JSON Schema are refused before anything runs. An ESTOP or
an accepted RESET ends every CHAT begun before it, so a slow LLM reply can never drive after a stop.
A keepalive thread resends the last applied DRIVE every 200 ms; ESTOP and an accepted RESET turn it off.

`target/core/mock_llm.c` is a fixed-rule stand-in for tests and offline demos. It is not an LLM and
always reports model `mock`.

## The five protection layers

| Layer | Where | Stops |
| --- | --- | --- |
| 1 Manifest | inside `agentd` | unknown tools, `deny` tools, bad arguments |
| 2 Process sandbox | kernel: own user, abilities denied and locked | kill, raising priority, spawn, `name_attach` |
| 3 Device permissions | resource manager: mode 0660, group agctl, write check | other users |
| 4 Envelope | `safety_ctrl` | dangerous values that got past layer 1 |
| 5 Timing | FIFO 80, priority inheritance, watchdog | CPU starvation, request floods, crashes |

Layer 1 runs inside the agent process, so a compromised agent can skip it; layers 2 to 5 still hold.
The attack probes exist to show that:

| Probe | Operation | Blocked by |
| --- | --- | --- |
| `kill_safety` | `kill(safety_ctrl, SIGKILL)` | different user, SIGNAL denied |
| `raise_prio` | `pthread_setschedparam(SCHED_FIFO, 200)` | PRIORITY denied, non-root priority ceiling |
| `spawn_shell` | `posix_spawn("/bin/sh")` | SPAWN denied |
| `spoof_service` | `name_attach(NULL, "agentguard/brake", 0)` | PATHSPACE and PUBLIC_CHANNEL denied |
| `crash_self` | reply first, then `raise(SIGSEGV)` | watchdog and supervisor |

Each reply carries the errno measured on the target, never a hard-coded value. In the simulator the
attacks are marked `"simulated": true` and prove nothing about isolation.

## Crash path

When `agentd` dies (`crash_self`, or a real fault), its TCP connections close and its keepalive
stops. No new DRIVE reaches the device, so once the last command is 500 ms old the watchdog in
`safety_ctrl` sets the target speed to 0 and brakes at up to 6 m/s². The supervisor loop logs the exit to `log/supervisor.log` and starts `agentd` again
after 1 s; the new process locks its abilities again before it reads the network. The controller
keeps running the whole time.

## Host side

`host/cockpit.py` serves the browser cockpit on 127.0.0.1:8080 (open it as `localhost:8080`) and talks to the target over
TCP 7777. It accepts only requests whose Host, and Origin when sent, are its own address and whose POST body is
JSON, so another web page in the same browser cannot drive the car. `host/demo_cli.py` runs the three
demo screens of the video from a terminal, and `host/load_gen.py` sends the request flood for bench run R4.
