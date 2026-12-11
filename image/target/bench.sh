#!/bin/sh
# SPDX-License-Identifier: MIT
# bench.sh: one bench run of safety_ctrl on the QNX target (docs/SPEC.md, tier 4 matrix).
# Usage: bench.sh R1|R2|R4 [seconds]   (default 60 s = 6000 ticks)
#   R1  safety_ctrl at FIFO 80, no load
#   R2  same, with cpu_hog -n 2 -p 50 -b 45 -s 5 running
#   R4  same, with agentd running so the host can send it load_gen.py traffic
# Writes bench/<run>.csv (tick,lateness_us) and bench/<run>.txt (safety_ctrl's summary line).
# The output describes safety_ctrl's own tick lateness only: no comparison of schedulers or OSes.
# The demo stack is stopped for the run (the bench owns the device) and started again after, also
# when the run is interrupted. R4 is the target side of run-bench.sh's R4 (load_gen.py on the host).
AG=${AG:-/data/agentguard}
RUN=$1
SECS=${2:-60}
case "$RUN" in
    R1|R2|R4) ;;
    *) echo "usage: bench.sh R1|R2|R4 [seconds]" >&2; exit 2 ;;
esac
case "$SECS" in
    ''|*[!0-9]*) echo "bench.sh: seconds must be a whole number" >&2; exit 2 ;;
esac

mkdir -p "$AG/bench" "$AG/log"
chown 1000:1100 "$AG/bench"   # safety_ctrl writes the CSV after it drops to ctrl (1000)
CSV=$AG/bench/$RUN.csv
SUM=$AG/bench/$RUN.txt
rm -f "$CSV" "$SUM"
if ! sh "$AG/stop.sh" >/dev/null; then
    echo "bench.sh: could not stop the demo stack" >&2
    exit 1
fi

HOG=
AGENT=
CTRL=
# verify on QNX: slay <name>, as in stop.sh
trap 'kill $HOG $CTRL 2>/dev/null; [ -n "$AGENT" ] && slay agentd >/dev/null 2>&1; sh "$AG/start.sh" >/dev/null; exit 130' INT TERM
if [ "$RUN" = R2 ]; then
    "$AG/bin/cpu_hog" -n 2 -p 50 -b 45 -s 5 </dev/null >"$AG/log/cpu_hog.log" 2>&1 &
    HOG=$!
fi
"$AG/bin/safety_ctrl" -p 80 -u 1000 -g 1100 -t "$SECS" -o "$CSV" </dev/null >"$SUM" 2>"$AG/log/bench-$RUN.log" &
CTRL=$!
R4_FAIL=
if [ "$RUN" = R4 ]; then
    # verify on QNX: waitfor <path> <seconds>
    if waitfor /dev/agentguard/vehicle 5; then
        MOCK=
        [ -f "$AG/mock" ] && MOCK=-m
        # verify on QNX: on -u uid:gid -p prio, as in start.sh
        on -u 1001:1100 -p 10 "$AG/bin/agentd" -c "$AG/llm.conf" $MOCK </dev/null >>"$AG/log/agentd.log" 2>&1 &
        AGENT=$!
        echo "bench.sh: R4: agentd started; send the load_gen.py traffic now"
    else
        echo "bench.sh: R4: /dev/agentguard/vehicle did not appear" >&2
        R4_FAIL=1
        kill "$CTRL" 2>/dev/null
    fi
fi
wait "$CTRL"
RC=$?
trap - INT TERM
[ -n "$HOG" ] && kill "$HOG" 2>/dev/null
# verify on QNX: slay <name>, as in stop.sh
[ -n "$AGENT" ] && slay agentd >/dev/null 2>&1
sh "$AG/start.sh" >/dev/null

if [ -n "$R4_FAIL" ] || [ "$RC" -ne 0 ] || [ ! -s "$CSV" ]; then
    echo "bench.sh: $RUN failed (safety_ctrl exit $RC); see $AG/log/bench-$RUN.log" >&2
    exit 1
fi
echo "bench.sh: $RUN: $(cat "$SUM")"
echo "bench.sh: csv $CSV"
