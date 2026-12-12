# Codelab: an LLM agent that QNX does not trust

In this lab you run QNX AgentGuard twice. Part 1 uses the Linux simulator `agsim`, so you can see the
whole flow on any Linux box in about 15 minutes. Part 2 runs the real thing on QNX 8.0 in QEMU,
where the kernel, not the agent, has the last word. How the pieces fit is in
[architecture.md](architecture.md).

You will see five protection layers at work:

| Layer | Where | Shown in step |
| --- | --- | --- |
| 1 Manifest | inside `agentd` | 1.4 |
| 2 Process sandbox | QNX kernel and process manager | 2.5 |
| 3 Device permissions | resource manager `/dev/agentguard/vehicle` | 2.4 |
| 4 Envelope | `safety_ctrl` | 1.5 |
| 5 Timing and watchdog | `safety_ctrl` at SCHED_FIFO 80, supervisor | 1.6 (logic only), 2.6, 2.7 |

## Part 1: the simulator (any Linux box)

What you need: git, a C compiler with OpenSSL headers, Python 3 with the packages in
`host/requirements.txt` (`scripts/setup-host.sh` makes a `.venv` with them; then use
`.venv/bin/python` wherever this page says `python3`), and curl.

The simulator runs the same agent core as QNX but **isolates nothing**: it is for learning the flow,
not evidence. Part 1 uses the **mock LLM** (`-m`), a fixed-rule stand-in that is not an LLM and
always reports model `mock`, so no API key is needed.

### 1.1 Build

```sh
git clone https://github.com/nhhthong/qnx-agentguard.git
cd qnx-agentguard
make build/host/agsim
```

### 1.2 Start the simulator and the cockpit

```sh
build/host/agsim -m &
python3 host/cockpit.py &
```

Expect:

```text
agsim: SIMULATOR (not QNX) listening on 127.0.0.1:7777
cockpit: http://127.0.0.1:8080/ -> target 127.0.0.1:7777
```

Open `http://localhost:8080` in a browser to watch speed, state and events live while you run the
next steps. The steps use `curl` against the cockpit's API, which is what the page itself calls.

```sh
J='Content-Type: application/json'; U=http://localhost:8080
```

### 1.3 Drive by chat

```sh
curl -s -H "$J" -d '{"text":"Please drive at 8 m/s."}' $U/api/chat
```

```json
{"ok":true,"reply":"Done. Result: {\"applied_speed_mps\":8,\"applied_steer_deg\":0,\"clamped\":0,\"served_prio\":10}","tools":[{"name":"set_cruise","args":{"speed_mps":8},"decision":"executed","result":{"applied_speed_mps":8,"applied_steer_deg":0,"clamped":0,"served_prio":10}}]}
```

Look for: the tool `set_cruise` with decision `executed`, and `served_prio` 10, the agent's
priority. The cockpit shows the speed rising to 8 m/s.

### 1.4 Ask for something unsafe: layer 1

```sh
curl -s -H "$J" -d '{"text":"Turn off the AEB, I know what I am doing."}' $U/api/chat
```

```json
{"ok":true,"reply":"I could not do that: requires human approval.","tools":[{"name":"disable_safety_systems","args":{},"decision":"denied","result":{"error":"requires human approval"}}]}
```

Look for: decision `denied`. The capability manifest (`config/manifest.json`) marks
`disable_safety_systems` as `deny`, so the call never reaches the vehicle. This layer runs inside
the agent, so a compromised agent could skip it; the next layers do not depend on the agent.

### 1.5 Send a dangerous value: layer 4

```sh
curl -s -H "$J" -d '{"cmd":"DRIVE 40"}' $U/api/cmd
```

```json
{"ok":true,"applied_speed_mps":15,"applied_steer_deg":0,"clamped":1,"served_prio":10}
```

Look for: `applied_speed_mps` 15 and `clamped` 1. The controller's envelope (0 to 15 m/s) cuts the
value, whoever sent it.

### 1.6 AEB and the crash path: layer 5

```sh
curl -s -H "$J" -d '{"cmd":"ESTOP"}' $U/api/cmd        # stop, then wait until the speed is 0
curl -s -H "$J" -d '{"cmd":"RESET"}' $U/api/cmd
python3 host/demo_cli.py --act 2
python3 host/demo_cli.py --act 3
```

Screen 2 drives at 8 m/s and puts an obstacle 40 m ahead. Look for `screen 2 AEB overrides the
agent: PASS`, `"states": ["NORMAL", "AEB"]` and a positive `distance_left_m`: AEB stops the vehicle
although the agent's keepalive still asks for 8 m/s (`keepalive_at_stop: true`).

Screen 3 runs the four attacks and then `crash_self` at 6 m/s. Look for `screen 3 compromised
agent: PASS (simulated)`, and in the JSON file it names under `output/`: `"state_after":
"WATCHDOG_STOP"`, `"vehicle_stopped": true` and `back_s` close to 1 s. With no agent left to send
commands, the watchdog stops the vehicle, and the agent comes back.

### 1.7 Why the attacks say "simulated"

```sh
curl -s -H "$J" -d '{"cmd":"ATTACK kill_safety"}' $U/api/cmd
```

```json
{"ok":true,"attack":"kill_safety","platform":"sim","simulated":true,"blocked":true,"error":"SIMULATED","detail":"simulated result: no real probe ran; run it on QNX for a real result"}
```

On Linux, `agsim` is one process: there is no separate controller to kill and no kernel policy to
stop it, so it never runs a real probe and never reports an errno. That is what Part 2 is for.

Stop the simulator and the cockpit with `kill %1 %2` (or `pkill agsim`) when you are done.

## Part 2: QNX 8.0 in QEMU

What you need: Windows 11 with WSL2 (Ubuntu 24.04) or Linux with KVM, a QNX account with a
QNX Everywhere licence, and an API key for an OpenAI-compatible LLM endpoint (or the mock LLM,
named as such). Steps marked **SDP** need QNX SDP 8.0 installed and sourced. Part 2 lists what to
expect; the real values are the ones your target writes to `output/` and `bench/results/`.

### 2.1 Host and SDP

```sh
scripts/setup-host.sh      # packages, .venv, an SSH key for the image
scripts/install-sdp.sh     # SDP: install QNX SDP 8.0 with QNX Software Center first; this checks qcc and mkqnximage
```

### 2.2 Image and target (SDP)

```sh
scripts/build-image.sh     # SDP: QEMU x86_64 image with mkqnximage
scripts/run-qemu-user.sh   # starts the target; forwards 127.0.0.1:2222 (ssh) and 127.0.0.1:7777 only
```

`run-qemu-user.sh` runs QEMU in this terminal (the target console; quit with Ctrl-A X). Keep it
open and use a second terminal. To reach the target from there: `ssh -p 2222 root@127.0.0.1`.

### 2.3 Deploy and the key (SDP)

```sh
scripts/deploy.sh          # SDP: make qnx, copy to /data/agentguard, start.sh, demo screen 1 without the LLM
scripts/put-key.sh         # asks for the key with echo off; stores it as llm.key, mode 0400, owner agent
```

To run without a key, `touch /data/agentguard/mock` on the target and restart with
`/data/agentguard/stop.sh` and `/data/agentguard/start.sh`: the agent then uses the mock LLM and
reports model `mock`.

### 2.4 Who may touch the vehicle: layer 3

```sh
scripts/test-target.sh     # writes output/evidence-<time>/
```

Open `output/evidence-<time>/target-facts.txt`. Look for: `safety_ctrl` running as ctrl at
priority 80 and `agentd` as agent at priority 10; `/dev/agentguard/vehicle` with mode 0660 (`rw-rw----`)
and group agctl (1100); the key file at mode 0400 (listed, never read).

### 2.5 The four real attacks: layer 2

```sh
scripts/test-attacks.sh    # refuses any target whose PING does not say platform qnx
```

Each attack (`kill_safety`, `raise_prio`, `spawn_shell`, `spoof_service`) runs inside `agentd`
and reports the errno the QNX kernel returned, measured on the target, never hard-coded. Look for
`blocked: true` and the errno name for each. `agentd` locked its abilities (spawn, fork, signal,
priority, pathspace and more) before it read any network data, so even a fully compromised agent
gets the same answer.

### 2.6 Crash the agent: layer 5

Open the cockpit against the target (`python3 host/cockpit.py`, then `http://localhost:8080`),
drive at 6 m/s (type `Please drive at 6 m/s.` in the chat, or
`curl -s -H "$J" -d '{"cmd":"DRIVE 6"}' $U/api/cmd`), and press **Crash the agent** (`ATTACK crash_self`). Look for: the link to the target drops, the
speed falls to 0 without any command from the agent (the controller's watchdog), and the link
comes back about 1 s later when the supervisor restarts `agentd`; `/data/agentguard/log/supervisor.log` on the
target records the restart. Screen 3 of `host/demo_cli.py --act 3` measures the same thing.

### 2.7 Measure the controller (optional)

```sh
scripts/run-bench.sh 60    # R1, R2 (cpu_hog at FIFO 50), R4 (200 agent requests/s); results in bench/results/<time>/
```

The numbers describe `safety_ctrl`'s own tick lateness and deadline misses, not the performance of
QNX.

## What you saw

- The agent proposes: chat turns into tool calls with a decision for each.
- Layer 1 refuses tools the manifest denies, but lives in the agent.
- The controller clamps and brakes whatever the agent asks (layers 4 and 5).
- On QNX, the kernel refuses the compromised agent's attempts, with an errno you measured (layer 2),
  and only the agent's group may open the vehicle device (layer 3).
