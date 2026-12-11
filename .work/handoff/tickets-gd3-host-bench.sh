#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Creates the gd3-host-bench epic and its tickets on GitHub. Run from the repo root.
# Each issue body is its ticket file. Afterwards, write each number into the ticket's Tracker line.
set -euo pipefail
R=repos/nhhthong/qnx-agentguard
D=.work/tickets/gd3-host-bench
id() { gh api "$R/issues/$1" --jq .id; }
epic=$(gh api $R/issues -f title="Epic: GĐ3 host programs, scripts and bench tools" \
    -f body="Host programs (target_link, demo_cli, cockpit, load_gen, plot.py), target and host scripts, acceptance scripts. Tickets T-18 to T-23 in .work/tickets/gd3-host-bench." \
    -f "labels[]=epic" --jq .number); echo "epic #$epic"
declare -A num
mk() {  # mk <ID> <file> <label> <blocker IDs...>
    local tid=$1 file=$2 label=$3 t; shift 3
    t=$(head -1 "$D/$file" | sed 's/^# //')
    num[$tid]=$(gh api $R/issues -f title="$t" -F body=@"$D/$file" -f "labels[]=$label" --jq .number)
    echo "$tid #${num[$tid]}"
    gh api -X POST $R/issues/$epic/sub_issues -F sub_issue_id="$(id "${num[$tid]}")" >/dev/null || echo "sub-issue link failed for $tid"
    for b in "$@"; do
        gh api -X POST $R/issues/${num[$tid]}/dependencies/blocked_by -F issue_id="$(id "${num[$b]}")" >/dev/null || echo "blocked_by $tid<-$b failed"
    done
}
mk T-18 18-T-18-target-link-demo-cli.md feature
mk T-19 19-T-19-cockpit.md feature T-18
mk T-20 20-T-20-target-scripts-image.md task
mk T-21 21-T-21-host-scripts.md task T-18 T-20
mk T-22 22-T-22-load-gen-plot.md feature T-18
mk T-23 23-T-23-acceptance-scripts.md task T-20 T-21 T-22
