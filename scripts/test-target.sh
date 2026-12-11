#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# test-target.sh: the acceptance evidence from the QNX target (docs/SPEC.md, tier 4) into
# output/evidence-<time>/: target-facts.txt (processes with priority and user, device permissions,
# one read of the device, the key file's mode and owner, supervisor.log after the screens), the
# 3 demo screens (demo-<time>.json) and slog2.txt. The key file is listed, never read.
# Refuses a target whose PING does not say platform "qnx": simulator output is not evidence.
# Env: SSH_HOST (127.0.0.1), SSH_PORT (2222), SSH_USER (root), TARGET_HOST, TARGET_PORT, PYTHON.
set -euo pipefail
if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    echo "usage: scripts/test-target.sh   (writes output/evidence-<time>/; refuses a target that is not QNX)"
    exit 0
fi
cd "$(dirname "$0")/.."
AG=/data/agentguard
PYTHON=${PYTHON:-python3}
[ -x .venv/bin/python ] && [ "$PYTHON" = python3 ] && PYTHON=.venv/bin/python
HOST=${TARGET_HOST:-127.0.0.1}
TPORT=${TARGET_PORT:-7777}
SSH_OPTS=(-o BatchMode=yes -o UserKnownHostsFile=output/known_hosts -o StrictHostKeyChecking=accept-new
          -o ConnectTimeout=10)
tssh() { ssh "${SSH_OPTS[@]}" -p "${SSH_PORT:-2222}" "${SSH_USER:-root}@${SSH_HOST:-127.0.0.1}" "$@"; }

platform=$("$PYTHON" -c 'import sys; sys.path.insert(0, "host"); from target_link import TargetLink; print(TargetLink(sys.argv[1], int(sys.argv[2])).ping().get("platform"))' "$HOST" "$TPORT" 2>/dev/null) || {
    echo "test-target.sh: no answer from $HOST:$TPORT (or host/target_link.py failed)" >&2; exit 2; }
if [ "$platform" != qnx ]; then
    echo "test-target.sh: the target says platform '$platform', not 'qnx'; this is not QNX evidence" >&2
    exit 2
fi
OUT=output/evidence-$(date +%Y%m%d-%H%M%S)
mkdir -p "$OUT"
echo "test-target.sh: evidence goes to $OUT"

# One ssh session; each section is headed so the file reads on its own. ls -l on the key shows
# only its mode and owner.
# verify on QNX: pidin and pidin user print the priority and the user of each thread
tssh "echo '== pidin (priority)'; pidin | grep -E 'prio|safety_ctrl|agentd'
echo '== pidin user'; pidin user | grep -E 'name|safety_ctrl|agentd'
echo '== device permissions'; ls -l /dev/agentguard/vehicle
echo '== cat /dev/agentguard/vehicle'; cat /dev/agentguard/vehicle
echo '== key file (mode and owner only)'; ls -l $AG/llm.key 2>&1
true" >"$OUT/target-facts.txt" 2>&1 || echo "test-target.sh: some target facts failed; see $OUT/target-facts.txt" >&2

demo=0
"$PYTHON" host/demo_cli.py --host "$HOST" --port "$TPORT" --act all --out "$OUT" || demo=$?

# After the screens, so the log shows screen 3's crash_self and the restart.
echo "== supervisor.log (after the demo screens)" >>"$OUT/target-facts.txt"
tssh "tail -n 20 $AG/log/supervisor.log" >>"$OUT/target-facts.txt" 2>&1 || true
# verify on QNX: slog2info -b <buffer set> prints that buffer set's log
tssh "echo '== slog2 safety_ctrl'; slog2info -b safety_ctrl; echo '== slog2 agentd'; slog2info -b agentd; true" \
    >"$OUT/slog2.txt" 2>&1 || echo "test-target.sh: slog2 failed; see $OUT/slog2.txt" >&2

echo "test-target.sh: demo screens exited with $demo; files in $OUT"
exit "$demo"
