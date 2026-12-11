#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# deploy.sh: builds AgentGuard for QNX and puts it on the running QEMU target (docs/SPEC.md,
# "Script"): make qnx, stop.sh, binaries, manifest, llm.conf (or the example), the host's CA
# bundle and the target scripts go to /data/agentguard; then start.sh and demo screen 1 with
# --no-llm. A target that already has an llm.conf keeps it unless config/llm.conf exists here.
# The API key is not touched here: that is put-key.sh.
# Env: SSH_HOST (127.0.0.1), SSH_PORT (2222), SSH_USER (root), CA_BUNDLE, PYTHON, QNX_SDP.
set -Eeuo pipefail   # -E: the ERR trap also sees failures inside tssh and tscp
if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    echo "usage: scripts/deploy.sh   (target from scripts/run-qemu-user.sh; SSH_PORT, SSH_USER, CA_BUNDLE)"
    exit 0
fi
cd "$(dirname "$0")/.."
QB=build/qnx-x86_64          # the QEMU image is x86_64
AG=/data/agentguard
CA_BUNDLE=${CA_BUNDLE:-/etc/ssl/certs/ca-certificates.crt}
PYTHON=${PYTHON:-python3}
[ -x .venv/bin/python ] && [ "$PYTHON" = python3 ] && PYTHON=.venv/bin/python
if [ -z "${QNX_HOST:-}" ] && [ -f "${QNX_SDP:-$HOME/qnx800}/qnxsdp-env.sh" ]; then
    # verify on QNX: the SDP's environment script sets QNX_HOST, QNX_TARGET and PATH for qcc
    set +u; source "${QNX_SDP:-$HOME/qnx800}/qnxsdp-env.sh" >/dev/null; set -u
fi
mkdir -p output
# A fresh image has a new host key: build-image.sh removes output/known_hosts.
# verify on QNX: mkqnximage --ssh-ident lets root log in with this key, and the image keeps its
# host key across boots (otherwise accept-new refuses the second boot)
SSH_OPTS=(-o BatchMode=yes -o UserKnownHostsFile=output/known_hosts -o StrictHostKeyChecking=accept-new
          -o ConnectTimeout=10)
DEST="${SSH_USER:-root}@${SSH_HOST:-127.0.0.1}"
PORT=${SSH_PORT:-2222}
tssh() { ssh "${SSH_OPTS[@]}" -p "$PORT" "$DEST" "$@"; }
tscp() { scp "${SSH_OPTS[@]}" -P "$PORT" "$@"; }

[ -f "$CA_BUNDLE" ] || { echo "deploy.sh: CA bundle $CA_BUNDLE not found; set CA_BUNDLE" >&2; exit 1; }
make qnx ARCH=x86_64

# stop.sh is missing on the first deploy; the target shell is QNX sh.
if ! tssh "if [ -x $AG/stop.sh ]; then $AG/stop.sh || exit 1; fi; mkdir -p $AG/bin $AG/log $AG/bench"; then
    echo "deploy.sh: could not stop the target (ssh or stop.sh failed); nothing copied" >&2
    exit 1
fi
trap 'echo "deploy.sh: failed after stop.sh, so the target is stopped; fix the error and run deploy.sh again" >&2' ERR
tscp "$QB/safety_ctrl" "$QB/agentd" "$QB/cpu_hog" "$DEST:$AG/bin/"
tscp config/manifest.json image/target/start.sh image/target/stop.sh image/target/bench.sh "$DEST:$AG/"
tscp "$CA_BUNDLE" "$DEST:$AG/ca-bundle.crt"
if [ -f config/llm.conf ]; then
    tscp config/llm.conf "$DEST:$AG/llm.conf"
else
    has=0
    tssh "test -f $AG/llm.conf" || has=$?
    if [ "$has" -eq 0 ]; then
        echo "deploy.sh: no config/llm.conf here; keeping the target's llm.conf"
    elif [ "$has" -eq 1 ]; then
        tscp config/llm.conf.example "$DEST:$AG/llm.conf"
    else
        false   # ssh failed: the ERR trap reports it
    fi
fi
# agentd (1001) reads the conf, the manifest and the CA bundle; the key stays 0400 (put-key.sh).
# verify on QNX: chmod and chown accept these forms on the target shell
tssh "chmod 0755 $AG/bin/* $AG/start.sh $AG/stop.sh $AG/bench.sh && chmod 0644 $AG/manifest.json $AG/llm.conf $AG/ca-bundle.crt && $AG/start.sh"
trap - ERR
# start.sh returns once safety_ctrl is up; agentd may need a moment before it listens.
"$PYTHON" -c 'import sys; sys.path.insert(0, "host"); from target_link import TargetLink; TargetLink("127.0.0.1", 7777).wait_online(timeout=10)' 2>/dev/null \
    || { echo "deploy.sh: agentd is not answering on 127.0.0.1:7777 after 10 s; see $AG/log on the target" >&2; exit 1; }
"$PYTHON" host/demo_cli.py --act 1 --no-llm
