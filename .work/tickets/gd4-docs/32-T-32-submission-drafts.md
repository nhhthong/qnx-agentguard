# T-32: Devpost text and video shot list ready for the owner

**Type:** task
**Parent:** gd4-docs
**Requirements:** R15.4, R15.5
**Blocked by:** T-30
**Status:** done
**Tracker:** #75
**New infrastructure:** none
**Files:** .work/handoff/devpost.md, .work/handoff/video-script.md
**Proof:** `.work/handoff/devpost.md` has the Devpost fields (tagline, story sections, category Automotive & Mobility, bonus Best use of QNX-specific Technologies, Built with: QNX SDP 8.0, C, OpenSSL, Python) in English; `.work/handoff/video-script.md` has 6 scenes adding up to under 3:00 with the on-screen evidence for each; neither file holds a key, a user name or a third-party logo
**Step:** close
**Base:** 42fad54
**Baseline:** green: `make test` -> 1091 checks, 0 failures; 229 passed, 1 skipped

**What to build:** The owner pastes the Devpost text and records the video from a script, instead of writing both on the last day. The Devpost text tells the "LLM proposes, QNX decides" story, the threat model and the measured results (placeholders where QNX numbers are still pending). The video script follows the SPEC's six scenes with narration lines and what must be on screen. Submitting to Devpost and publishing the video stay with the owner (`Always pause` in workflow.md).

- [x] Devpost draft in English with every field the SPEC checklist names
- [x] Video script under 3:00, six scenes, narration in English, says "mock" on screen if the mock is used
- [x] Results placeholders point at T-33's README table, no invented number
- [x] Nothing submitted or published by the agent

## Test plan (added by /dev:implement-ticket)

Tier: docs (Standards + Spec review only)
Seams: the two drafts and the SPEC, README, cockpit labels and code they describe
Baseline: `make test` at Base

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| Devpost fields present, English | grep + review | tagline, story sections, category, bonus, Built with | ticket proof, SPEC checklist |
| Six scenes, under 3:00, on-screen labels real | review | times add to 2:45; labels checked against `host/static/cockpit.html` | SPEC video table |
| No invented number | grep + review | every result is a `<from README Results>` placeholder | ticket criterion 3 |
| No key, user name or logo | script + review | `scripts/check-secrets.sh`; reviewer | ticket proof |

Not applicable:
- submitting to Devpost and publishing the video: owner only

## Result

Goal: the owner pastes the Devpost text and records the video from a script instead of writing both on the last day.

What changed:
- `.work/handoff/devpost.md`: every Devpost field (tagline, category Automotive & Mobility, bonus Best use of QNX-specific Technologies, Built with QNX SDP 8.0, C, OpenSSL, Python), the story sections, the disclaimer, and a checklist for the owner. Results are placeholders that point at the README Results table; "Challenges" and "What we learned" are left for the owner's own words.
- `.work/handoff/video-script.md`: the SPEC's six scenes (2:45 in total) with what must be on screen and English narration, plus recording notes (mock on screen if used, no logo, no QNX performance claim).

Proof (run in this session):
- Times add to 2:45; narration is 25 to 40 words a scene, about 2.5 words per second.
- No number in either draft is a measured result; `scripts/check-secrets.sh` -> clean.
- Verdict: VERIFIED for content; nothing submitted or published.

Review (`dev:review-code`, Standards and Spec): Act on: attack buttons now use the cockpit's labels; scene 3 ends with Clear, E-stop, Reset so scene 5 can drive; "a flood cannot delay the loop" now says it runs at priority 10 and R4 measures it; the four-attacks claim now points at the README table. Consider (taken): a slot to name the mock, "an OpenAI-compatible LLM API" (only DeepSeek tested), "a JSON Schema subset", the disclaimer in the story text, a note for a real LLM that answers without calling the tool, the README shown locally instead of a page with a logo, the real cockpit row names. Dismissed: design constants (8 m/s, FIFO 80) are not results.

Verify on QNX: none. Owner: fill the placeholders from T-33, record the video, submit on Devpost.

Applied: implement-ticket, test-plan, review-code (Standards, Spec)
skip: Impact, Adversary: docs only, no code
