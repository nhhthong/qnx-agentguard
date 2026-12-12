# T-30: Architecture page with a diagram of the two processes and five layers

**Type:** task
**Parent:** gd4-docs
**Requirements:** R15.3
**Blocked by:** T-29
**Status:** ready
**Tracker:** none yet
**New infrastructure:** none
**Files:** docs/architecture.md, docs/images/architecture.svg, README.md
**Proof:** `docs/images/architecture.svg` opens in a browser offline and shows agentd, safety_ctrl, the resource manager link, the host cockpit and the five protection layers; README links `docs/architecture.md`; every file path named in `docs/architecture.md` exists (`grep -o` the paths and `ls` them)
**Step:**
**Base:**
**Baseline:**

**What to build:** One page that explains how the pieces fit: the untrusted `agentd` (uid, priority 10, abilities denied and locked), `safety_ctrl` (FIFO 80, the only writer to the vehicle), their single link `/dev/agentguard/vehicle`, the supervisor, the host cockpit over TCP 7777, and where each of the five protection layers sits. The diagram is a hand-written SVG (no third-party logo, readable on a dark and a light background) and is the one the video's first scene shows.

- [ ] `docs/architecture.md` covers processes, users and priorities, the devctl interface, TCP protocol, the five layers and the crash path, matching `docs/SPEC.md`
- [ ] SVG diagram in `docs/images/`, no external resource, no third-party logo
- [ ] README links the page from Overview or Threat model

## Test plan (added by /dev:implement-ticket)

## Result
