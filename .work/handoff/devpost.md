# Devpost draft (owner pastes and submits; the agent never submits)

Every number in this draft comes from the README Results table (T-33). Where a field says
`<from README Results>`, copy the value measured on QNX; do not submit a placeholder. If the demo or
the video used the mock LLM instead of a real one, say so in "What it does".

## Fields

- **Project name:** QNX AgentGuard
- **Tagline:** An LLM agent on QNX 8.0 that drives a simulated vehicle without ever being trusted: the LLM proposes, QNX decides.
- **Category:** Automotive & Mobility
- **Bonus:** Best use of QNX-specific Technologies
- **Built with:** QNX SDP 8.0, C, OpenSSL, Python
- **Repository:** <public repo URL, tag `v1.0-submission`>
- **Video:** <public video URL (not unlisted), under 3:00>
- **Codelab:** `docs/codelab.md` in the repository

## Story

### Inspiration

Tool-calling LLM agents are moving into cars, robots and machines. An agent like that can be
prompt-injected, can hallucinate a dangerous command and can simply crash. We wanted an agent that is
useful but never trusted, where a fault in the agent becomes a fault that is isolated, measured and
logged instead of a fault in the vehicle.

### What it does

You chat with the agent in a browser cockpit ("Please drive at 8 m/s."). The agent, `agentd`, runs
natively on QNX 8.0 and calls tools through an OpenAI-compatible LLM API.
<owner: if the mock was used, add: "The video uses the built-in mock LLM (model shown as mock), not a real LLM."> It never touches the vehicle
directly: every command goes to a separate controller, `safety_ctrl`, through one resource manager
device.

- A dangerous command (40 m/s, 90° steering) is clamped by the controller's safety envelope.
- With an obstacle ahead, AEB in a 10 ms loop at `SCHED_FIFO` 80 overrides the agent.
- A tool outside the agent's rights, such as "turn off the AEB", is denied before it runs.
- If the agent is taken over and tries to kill the controller, raise its priority, start a shell or
  spoof the brake service, the QNX kernel refuses it. The cockpit shows the real errno returned on
  the target: <from README Results, attack table>.
- If the agent crashes while the vehicle moves, the controller's watchdog brakes the vehicle to 0
  and a supervisor restarts the agent: <from README Results, crash table>.

### How we built it

- `safety_ctrl` (user ctrl, `SCHED_FIFO` 80) owns the vehicle model and is its only writer. It
  exposes `/dev/agentguard/vehicle` with `resmgr_attach`, mode 0660, group agctl, and runs its loop
  from a 10 ms timer pulse on a private channel.
- `agentd` (user agent, priority 10) denies and locks its `procmgr` abilities (spawn, fork, signal,
  priority, pathspace and more) before it reads any network data. It talks to the controller with
  `devctl()`, so the controller serves each agent request at the agent's priority (message-driven
  priority), so a request flood runs at priority 10 and cannot preempt the FIFO 80 loop (bench run
  R4 measures this: <from README Results, R4>).
- The agent core is portable C11 with a capability manifest and checks against a JSON Schema
  subset on every tool call; the LLM is reached over HTTPS with OpenSSL.
- A supervisor loop restarts `agentd` and logs each exit.
- On the host, a Python cockpit and demo CLI talk to the target over TCP 7777, forwarded from QEMU
  to 127.0.0.1 only. A Linux simulator, `agsim`, runs the same core for development and tests and
  marks everything it shows as simulated.
- Target: QEMU x86_64 built with `mkqnximage`, on Windows 11 with WSL2.

### Challenges we ran into

<owner: two or three real ones from the build, for example getting TLS and DNS working inside the
QEMU guest, or locking abilities in the right order before the first network read>

### Accomplishments that we're proud of

- Four attacks from a compromised agent are refused by the kernel, with the real errno shown live,
  not a hard-coded message: <from README Results, attack table>.
- The layers below the agent hold even when the agent itself is fully compromised: the manifest
  runs inside the agent, so it can be skipped, but the kernel, the device permissions, the envelope
  and the timing cannot.
- The controller's timing is measured on QNX under CPU load and request spam:
  <from README Results, R1, R2, R4>. These runs measure our own software, not QNX.

### What we learned

<owner: what QNX's abilities, resource managers and message-driven priority made simple, in your
own words>

### Disclaimer

Independent hackathon project; not affiliated with or endorsed by BlackBerry QNX.

### What's next

- Authentication on the TCP port (today it is open: `agentd` listens on all interfaces of the target, and QEMU forwards the port to 127.0.0.1 only).
- A watchdog for an agent that hangs inside an LLM call (today only a crash or a silent agent is
  caught).
- A 2-D vehicle model and a run on aarch64le hardware (today aarch64le is build-only).
- Moving the API key out of the agent's memory.

## Before submitting (owner)

- [ ] Every `<...>` above replaced with a measured value or the owner's own words
- [ ] No API key, user name or third-party logo in the text, screenshots or video
- [ ] "Independent hackathon project; not affiliated with or endorsed by BlackBerry QNX." in the
      description
- [ ] Video is public, under 3:00, English; says "mock" on screen if the mock LLM was used
- [ ] Draft saved on Devpost before 18:00 on 15/12 (Vietnam time); submitted before 20:00
