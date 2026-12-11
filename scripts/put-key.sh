#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# put-key.sh: stores the LLM API key on the target (docs/SPEC.md, "Script"). Reads it with echo
# off and sends it on ssh's stdin, so it is never on a command line, in a host file, in a log or
# in this script's output. On the target it becomes /data/agentguard/llm.key, mode 0400, owner
# 1001:1100 (agent:agctl); then agentd is stopped and the supervisor in start.sh restarts it,
# which reads the new key. Env: SSH_HOST (127.0.0.1), SSH_PORT (2222), SSH_USER (root).
{ set +x; } 2>/dev/null   # xtrace would print the key
set -euo pipefail
export LC_ALL=C   # the character checks below are byte ranges
if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    echo "usage: scripts/put-key.sh   (prompts for the key; SSH_PORT, SSH_USER)"
    exit 0
fi
cd "$(dirname "$0")/.."
AG=/data/agentguard
key=
trap 'key=; stty echo 2>/dev/null || true' EXIT
printf 'LLM API key (not shown): ' >&2
IFS= read -rs key || true
printf '\n' >&2
if [ -z "$key" ]; then
    echo "put-key.sh: empty key, nothing sent" >&2
    exit 1
fi
# agentd takes printable ASCII (0x21-0x7e) and fewer than 512 bytes with the newline (llm_conf.c).
case "$key" in
    *[!!-~]*) echo "put-key.sh: the key has spaces, control or non-ASCII characters (a Windows CR?); nothing sent" >&2; exit 1 ;;
esac
if [ "${#key}" -gt 510 ]; then
    echo "put-key.sh: the key is longer than 510 characters; nothing sent" >&2
    exit 1
fi
mkdir -p output
# umask 077 keeps the temporary file private before chmod; mv replaces the old key in one step.
# verify on QNX: chown 1001:1100 and slay agentd on the target shell
remote="rm -f $AG/llm.key.tmp && umask 077 && { cat > $AG/llm.key.tmp && chown 1001:1100 $AG/llm.key.tmp && chmod 0400 $AG/llm.key.tmp && mv -f $AG/llm.key.tmp $AG/llm.key || { rm -f $AG/llm.key.tmp; exit 1; }; } && (slay agentd >/dev/null 2>&1; true)"
# -T: no remote terminal, which would echo the key back; BatchMode: no password prompt.
if printf '%s\n' "$key" | ssh -T -o BatchMode=yes -o UserKnownHostsFile=output/known_hosts -o StrictHostKeyChecking=accept-new \
        -o ConnectTimeout=10 -p "${SSH_PORT:-2222}" "${SSH_USER:-root}@${SSH_HOST:-127.0.0.1}" "$remote"; then
    key=
    echo "put-key.sh: key stored in $AG/llm.key (0400, 1001:1100); agentd restarts within about 1 s"
else
    key=
    echo "put-key.sh: ssh failed; the key was not stored" >&2
    exit 1
fi
