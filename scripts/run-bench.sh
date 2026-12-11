#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# run-bench.sh: the bench matrix on the QNX target (docs/SPEC.md, tier 4): R1 and R2 through the
# target's bench.sh, R4 through bench.sh R4 while host/load_gen.py sends agentd 200 requests/s.
# The CSVs and summary lines come back to bench/results/<time>/, then bench/plot.py writes
# results.md and lateness.png there. Every number comes from the target's own files.
# Usage: scripts/run-bench.sh [seconds]   (default 60 per run)
# Env: SSH_HOST (127.0.0.1), SSH_PORT (2222), SSH_USER (root), TARGET_PORT (7777), PYTHON.
set -Eeuo pipefail
if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    echo "usage: scripts/run-bench.sh [seconds]   (R1, R2, R4 on the target; default 60 s each)"
    exit 0
fi
cd "$(dirname "$0")/.."
SECS=${1:-60}
case "$SECS" in
    ''|*[!0-9]*) echo "run-bench.sh: seconds must be a whole number" >&2; exit 2 ;;
esac
if [ "$SECS" -lt 15 ]; then
    echo "run-bench.sh: at least 15 seconds per run" >&2; exit 2
fi
AG=/data/agentguard
PYTHON=${PYTHON:-python3}
[ -x .venv/bin/python ] && [ "$PYTHON" = python3 ] && PYTHON=.venv/bin/python
SSH_OPTS=(-o BatchMode=yes -o UserKnownHostsFile=output/known_hosts -o StrictHostKeyChecking=accept-new
          -o ConnectTimeout=10)
DEST="${SSH_USER:-root}@${SSH_HOST:-127.0.0.1}"
PORT=${SSH_PORT:-2222}
tssh() { ssh "${SSH_OPTS[@]}" -p "$PORT" "$DEST" "$@"; }
tscp() { scp "${SSH_OPTS[@]}" -P "$PORT" "$@"; }

OUT=bench/results/$(date +%Y%m%d-%H%M%S)
mkdir -p "$OUT" output
echo "run-bench.sh: results go to $OUT"
# Ctrl-C: stopping safety_ctrl ends the target's bench.sh, which then restarts the demo stack itself.
# verify on QNX: slay safety_ctrl, as in stop.sh
trap 'echo "run-bench.sh: interrupted; stopping the bench on the target" >&2; kill $BENCH 2>/dev/null; tssh "slay safety_ctrl" || true; exit 130' INT TERM
BENCH=
for run in R1 R2; do
    echo "run-bench.sh: $run, $SECS s"
    tssh "$AG/bench.sh $run $SECS"
done

echo "run-bench.sh: R4, $SECS s, with load_gen at 200 requests/s"
tssh "$AG/bench.sh R4 $SECS" >"$OUT/bench-R4.log" 2>&1 &
BENCH=$!
# Wait for bench.sh's own word that the new agentd runs: before it, port 7777 may still be the
# demo stack's agentd, which bench.sh stops first.
for _ in $(seq 100); do
    grep -q "agentd started" "$OUT/bench-R4.log" && break
    kill -0 "$BENCH" 2>/dev/null || break
    sleep 0.2
done
if ! grep -q "agentd started" "$OUT/bench-R4.log"; then
    kill "$BENCH" 2>/dev/null || true
    echo "run-bench.sh: bench.sh R4 did not start agentd; see $OUT/bench-R4.log" >&2
    exit 1
fi
# The recording began just before agentd; the load stops 5 s early so it stays inside it.
lg=0
"$PYTHON" host/load_gen.py --port "${TARGET_PORT:-7777}" --rate 200 --seconds $((SECS - 5)) --wait 10 \
    --json "$OUT/load_gen.json" | tee "$OUT/load_gen.txt" || lg=$?
bench=0
wait "$BENCH" || bench=$?
trap - INT TERM
cat "$OUT/bench-R4.log"
if [ "$bench" -ne 0 ]; then
    echo "run-bench.sh: bench.sh R4 failed ($bench)" >&2
    exit 1
fi

FILES=("$DEST:$AG/bench/R1.csv" "$DEST:$AG/bench/R1.txt" "$DEST:$AG/bench/R2.csv" "$DEST:$AG/bench/R2.txt")
# R4 without its load is not R4: leave it out, so results.md lists it as missing.
[ "$lg" -eq 0 ] && FILES+=("$DEST:$AG/bench/R4.csv" "$DEST:$AG/bench/R4.txt")
tscp "${FILES[@]}" "$OUT/"
"$PYTHON" bench/plot.py "$OUT"
if [ "$lg" -ne 0 ]; then
    echo "run-bench.sh: load_gen exited with $lg, so R4 is left out of $OUT; run again" >&2
    exit 1
fi
echo "run-bench.sh: done; see $OUT/results.md"
