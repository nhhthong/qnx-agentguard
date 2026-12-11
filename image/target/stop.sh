#!/bin/sh
# SPDX-License-Identifier: MIT
# stop.sh: stops AgentGuard on the QNX target. The supervisor goes first, by its PID, so it does
# not restart agentd; then agentd and safety_ctrl are stopped by name. Returns once the device path
# is gone (at most 5 s), so a new safety_ctrl can register it.
AG=${AG:-/data/agentguard}
if [ -f "$AG/supervisor.pid" ]; then
    kill "$(cat "$AG/supervisor.pid")" 2>/dev/null
    rm -f "$AG/supervisor.pid"
fi
# verify on QNX: slay <name> stops every process with that name; non-zero when none runs
slay agentd >/dev/null 2>&1
slay safety_ctrl >/dev/null 2>&1   # verify on QNX: as above
# verify on QNX: the path disappears when safety_ctrl exits (resmgr detach)
i=0
while [ -e /dev/agentguard/vehicle ] && [ "$i" -lt 5 ]; do
    sleep 1
    i=$((i + 1))
done
if [ -e /dev/agentguard/vehicle ]; then
    echo "stop.sh: /dev/agentguard/vehicle still exists after 5 s" >&2
    exit 1
fi
echo "stop.sh: stopped"
exit 0
