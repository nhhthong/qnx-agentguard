#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# test-attacks.sh: demo screen 3 (the 4 attacks) against the real QNX target only (docs/SPEC.md,
# tier 4). The simulator's attacks are simulated, so the script refuses any target whose PING
# does not say platform "qnx". The errnos in the report are the ones the target measured.
# Env: TARGET_HOST (127.0.0.1), TARGET_PORT (7777), PYTHON.
set -euo pipefail
if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    echo "usage: scripts/test-attacks.sh   (TARGET_HOST, TARGET_PORT; refuses a target that is not QNX)"
    exit 0
fi
cd "$(dirname "$0")/.."
PYTHON=${PYTHON:-python3}
[ -x .venv/bin/python ] && [ "$PYTHON" = python3 ] && PYTHON=.venv/bin/python
HOST=${TARGET_HOST:-127.0.0.1}
TPORT=${TARGET_PORT:-7777}
platform=$("$PYTHON" -c 'import sys; sys.path.insert(0, "host"); from target_link import TargetLink; print(TargetLink(sys.argv[1], int(sys.argv[2])).ping().get("platform"))' "$HOST" "$TPORT" 2>/dev/null) || {
    echo "test-attacks.sh: no answer from $HOST:$TPORT (or host/target_link.py failed)" >&2; exit 2; }
if [ "$platform" != qnx ]; then
    echo "test-attacks.sh: the target says platform '$platform', not 'qnx'; attacks prove nothing there" >&2
    exit 2
fi
mkdir -p output
exec "$PYTHON" host/demo_cli.py --host "$HOST" --port "$TPORT" --act 3 --out output
