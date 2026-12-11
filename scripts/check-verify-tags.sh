#!/bin/sh
# SPDX-License-Identifier: MIT
# Every QNX API call in target/qnx/ that qcc has not compiled needs a `verify on QNX` comment
# on the same line or within WINDOW lines above it (CLAUDE.md section 7).
set -eu
WINDOW=${WINDOW:-12}
API='procmgr_|name_attach|name_detach|name_open|devctl[(]|resmgr_|dispatch_(create|context_alloc|block|handler_|unblock)|iofunc_|ThreadCtl|SchedSet|MsgSend|MsgReceive|ChannelCreate|ConnectAttach|access[(]AG_|setuid[(]|setgid[(]|setgroups[(]|slog2_register|slog2_set_verbosity|slogf[(]'
bad=0
for f in ${*:-target/qnx/*.c}; do
    awk -v win="$WINDOW" -v api="$API" -v file="$f" '
        /verify on QNX/ { last = NR }
        {
            line = $0
            if (line ~ /^[ \t]*(\/\*|\*|\/\/)/ || line ~ /^[ \t]*#/) next   # comments and directives
            sub(/\/\*.*\*\//, "", line)
            gsub(/"([^"\\]|\\.)*"/, "\"\"", line)   # string literals are not calls
            if (line ~ api && !(last && NR - last <= win) ) {
                printf "%s:%d: QNX API call without a `verify on QNX` comment within %d lines above: %s\n", file, NR, win, $0
                bad = 1
            }
        }
        END { exit bad }' "$f" || bad=1
done
[ "$bad" -eq 0 ] && echo "check-verify-tags: ok" || { echo "check-verify-tags: add /* verify on QNX: <what to check> */ above the call"; exit 1; }
