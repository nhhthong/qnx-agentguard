#!/bin/sh
# SPDX-License-Identifier: MIT
# start.sh: starts AgentGuard on the QNX target (docs/SPEC.md, "Khởi động trên target").
# Lives in /data/agentguard with the binaries, so a redeploy needs no new image.
# 1. safety_ctrl as root at FIFO 80; it drops to ctrl (1000:1100) after registering its path.
# 2. Waits for /dev/agentguard/vehicle.
# 3. A supervisor loop runs agentd as agent (1001:1100) at priority 10 and restarts it 1 s after
#    it exits, logging each restart to log/supervisor.log. Its PID goes to supervisor.pid.
# agentd gets -m (mock LLM) when the file /data/agentguard/mock exists.
# AG may be set to another directory for tests on a development host.
AG=${AG:-/data/agentguard}
mkdir -p "$AG/log"
MOCK=
[ -f "$AG/mock" ] && MOCK=-m
if [ -f "$AG/supervisor.pid" ] && kill -0 "$(cat "$AG/supervisor.pid")" 2>/dev/null; then
    echo "start.sh: already running; run stop.sh first" >&2
    exit 1
fi

# Background jobs let go of the caller's stdin and stdout, so an ssh session that runs this returns.
"$AG/bin/safety_ctrl" -p 80 -u 1000 -g 1100 </dev/null >"$AG/log/safety_ctrl.log" 2>&1 &
CTRL=$!
# verify on QNX: waitfor <path> <seconds> returns non-zero when the path does not appear in time
if ! waitfor /dev/agentguard/vehicle 5; then
    echo "start.sh: /dev/agentguard/vehicle did not appear; see $AG/log/safety_ctrl.log" >&2
    kill "$CTRL" 2>/dev/null
    exit 1
fi

( while true; do
    # verify on QNX: on -u uid:gid -p prio runs agentd as agent:agctl at priority 10 (R12.8)
    on -u 1001:1100 -p 10 "$AG/bin/agentd" -c "$AG/llm.conf" $MOCK >>"$AG/log/agentd.log" 2>&1
    echo "$(date) agentd exited with $?, restarting in 1 s" >>"$AG/log/supervisor.log"
    sleep 1
  done ) </dev/null >/dev/null 2>&1 &
echo $! >"$AG/supervisor.pid"
echo "start.sh: safety_ctrl and the agentd supervisor are running${MOCK:+ (mock LLM)}"
