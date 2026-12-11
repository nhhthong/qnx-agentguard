<!-- SPDX-License-Identifier: MIT -->
# Security policy plan (secpol level B)

Status: plan only, a stretch goal (docs/SPEC.md, scope: at most 4 hours in phase 3). It is the
first thing cut when a phase 3 gate slips. Nothing in this folder is built or loaded yet, and no
claim about it goes in the README, the video or the submission until it runs on QNX.

## Level A: what the build does today

The isolation shown in the demo needs no security policy:

- `safety_ctrl` starts as root, registers `/dev/agentguard/vehicle` (mode 0660, owner ctrl 1000,
  group agctl 1100), then drops to ctrl (1000:1100).
- `agentd` runs as agent (1001:1100) at priority 10 through `on -u 1001:1100 -p 10` (start.sh).
- `agentd` makes one `procmgr_ability()` call that denies and locks, for its non-root domain,
  SPAWN, FORK, PUBLIC_CHANNEL, PATHSPACE, SIGNAL, PRIORITY, SPAWN_SETUID, SPAWN_SETGID, SETUID and
  SETGID, and locks the root domain.
- The 4 probes (`kill_safety`, `raise_prio`, `spawn_shell`, `spoof_service`) report the errno
  measured at run time; `crash_self` shows the watchdog and the supervisor.

The image is built with `--secpol=open` (scripts/build-image.sh, ticket T-21), so no policy restricts anything.

## Level B: what a policy would add

A security policy gives each process a type and allows only what that type needs, checked by the
kernel and the resource managers instead of by the process itself. Level B means:

1. One type per process: `agentguard_ctrl_t` for safety_ctrl, `agentguard_agent_t` for agentd.
2. `agentguard_agent_t` gets only what agentd uses: a TCP socket on 7777, outbound TCP to the LLM
   endpoint, `open()` of the vehicle device, its files under `/data/agentguard`, timers. Nothing
   to spawn, fork, create a public channel, attach a path, signal another process or change
   priority or ids.
3. `agentguard_ctrl_t` gets what safety_ctrl uses after start-up: its device path, its pulse
   channel, its priority.
4. The policy is enforced (the image no longer uses `--secpol=open`), and the 4 probes are run
   again: they must still return blocked, now with the policy named as one reason.

## Steps for the owner (all to check against the installed SDP)

Every name below is unverified until the SDP's own documentation and tools confirm it.

1. Read the SDP's security policy guide; note the policy language, the compiler tool, how the
   compiled policy is put in the image, and how a process is started with a type.
2. Write `policy/agentguard.secpol` with the two types and the rules above; compile it.
3. Build an image that loads the compiled policy (replace `--secpol=open` in build-image.sh with
   the option the SDP's `mkqnximage --help` gives).
4. In start.sh, start each process with its type (the SDP gives the `on` option or the call).
5. Run `scripts/test-target.sh` and `scripts/test-attacks.sh`; keep the evidence only if all 3
   demo screens still pass and every probe is blocked.

If any step fails within the 4 hours, stop, keep level A, and say in the README that level B was
planned and not done.
