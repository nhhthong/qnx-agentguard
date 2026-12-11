# T-12: Capability manifest loader and schema validator

**Type:** feature
**Parent:** gd2-llm
**Requirements:** R2.6
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** #30
**New infrastructure:** none
**Files:** target/core/manifest.{h,c}, config/manifest.json, target/tests/test_core.c
**Proof:** `make test`: the shipped manifest loads 4 tools; a duplicate name and an unknown action are rejected; `set_cruise` speed 15 passes, 16 and an extra property are rejected; `emergency_stop` reason is checked by the ERE
**Step:**
**Base:**
**Baseline:**

**What to build:** Load `manifest.json` (4 tools: `get_telemetry`, `set_cruise`, `emergency_stop`, `disable_safety_systems`) and validate tool arguments against the schema subset (`type`, `properties`, `required`, `additionalProperties:false`, `minimum`/`maximum`, `maxLength`, `enum`, `pattern` as POSIX ERE).

- [ ] Duplicate tool names and unknown actions reject the whole manifest
- [ ] Every schema keyword in the subset is checked, with a test per keyword
- [ ] `regcomp` use is tagged `/* verify on QNX */`

## Test plan (added by /dev:implement-ticket)

## Result
