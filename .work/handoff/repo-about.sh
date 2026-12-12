#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Sets the GitHub About text and topics of the repo. For the owner to run from the repo root
# (needs gh signed in with admin rights on the repo). The agent does not run it.
set -euo pipefail
gh repo edit nhhthong/qnx-agentguard \
    --description "An LLM agent on QNX 8.0 that drives a simulated vehicle without being trusted: the LLM proposes, QNX decides." \
    --add-topic qnx --add-topic qnx-neutrino --add-topic microkernel --add-topic llm-agent \
    --add-topic ai-safety --add-topic automotive --add-topic real-time --add-topic c
