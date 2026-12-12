# T-30: Architecture page with a diagram of the two processes and five layers

**Type:** task
**Parent:** gd4-docs
**Requirements:** R15.3
**Blocked by:** T-29
**Status:** done
**Tracker:** #73
**New infrastructure:** none
**Files:** docs/architecture.md, docs/images/architecture.svg, README.md
**Proof:** `docs/images/architecture.svg` opens in a browser offline and shows agentd, safety_ctrl, the resource manager link, the host cockpit and the five protection layers; README links `docs/architecture.md`; every file path named in `docs/architecture.md` exists (`grep -o` the paths and `ls` them)
**Step:** close
**Base:** d1748a4
**Baseline:** green: `make test` -> 1091 checks, 0 failures; 229 passed, 1 skipped

**What to build:** One page that explains how the pieces fit: the untrusted `agentd` (uid, priority 10, abilities denied and locked), `safety_ctrl` (FIFO 80, the only writer to the vehicle), their single link `/dev/agentguard/vehicle`, the supervisor, the host cockpit over TCP 7777, and where each of the five protection layers sits. The diagram is a hand-written SVG (no third-party logo, readable on a dark and a light background) and is the one the video's first scene shows.

- [x] `docs/architecture.md` covers processes, users and priorities, the devctl interface, TCP protocol, the five layers and the crash path, matching `docs/SPEC.md`
- [x] SVG diagram in `docs/images/`, no external resource, no third-party logo
- [x] README links the page from Overview or Threat model

## Test plan (added by /dev:implement-ticket)

Tier: docs (Standards + Spec review only)
Seams: docs/architecture.md and the code and SPEC it describes; the SVG source
Baseline: `make test` at Base

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| Every path named in the page exists | script | `grep -o` the paths, `ls` each -> all exist | ticket proof |
| SVG well-formed, no external resource, no logo | script + review | XML parse; no href, `<image>` or font import | ticket criterion 2 |
| Page matches SPEC and code | review | Standards + Spec reviewer opened SPEC and the sources | ticket criterion 1 |
| README links the page | grep | `grep -n architecture README.md` | ticket criterion 3 |

Not applicable:
- rendering the SVG here: no renderer in the cloud session; layout checked from coordinates (owner: open the SVG in a browser once)

## Result

Goal: one page that shows how agentd, safety_ctrl, the device, the supervisor and the host cockpit fit, and where each of the five layers sits.

What changed:
- `docs/architecture.md`: processes, users and priorities; the devctl interface; the control loop; agentd's ability lock and the TCP protocol; the five layers with the attack probes; the crash path; the host side. English, every path checked.
- `docs/images/architecture.svg`: hand-written diagram with its own background (light and dark pages), no external resource, no logo.
- `README.md`: Overview links the page; the Threat model section shows the diagram.

Proof (run in this session):
- Every repo path named in the page exists (`grep -o` and `ls`); the SVG parses as XML and has no href, `<image>` or external font; `scripts/check-secrets.sh` -> clean.
- Verdict: VERIFIED for content; the SVG was not rendered here (no renderer in the cloud).

Review (`dev:review-code`, Standards and Spec): Act on: the crash path said the vehicle reaches 0 within 500 ms, but the watchdog starts after 500 ms and brakes at up to 6 m/s² -> reworded (the SPEC attack table says "≤ 500 ms" just as loosely; said in the PR); "a flood never delays the loop" claimed an unmeasured result -> now says the flood runs at priority 10 and R4 measures it. Consider (taken): root-domain entry, Origin only when sent, demo_cli's three screens, EBADMSG and EINVAL, two SVG labels crossing box edges, localhost vs 127.0.0.1. Dismissed: "OpenAI-compatible" (not a brand logo).

Verify on QNX: none. Owner: open `docs/images/architecture.svg` in a browser once (light and dark) before the video uses it.

Applied: implement-ticket, test-plan, review-code (Standards, Spec)
skip: Impact, Adversary: docs only, no code
