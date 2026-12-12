#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Creates the review-fixes and gd4-docs epics and their tickets on GitHub. Run from the repo root.
# Each issue body is its ticket file. Afterwards, write each number into the ticket's Tracker line.
set -euo pipefail
R=repos/nhhthong/qnx-agentguard
id() { gh api "$R/issues/$1" --jq .id; }
declare -A num
epic() {  # epic <title> <body> -> prints the new issue number
    gh api $R/issues -f title="$1" -f body="$2" -f "labels[]=epic" --jq .number
}
mk() {  # mk <epic number> <dir> <ID> <file> <label> <blocker IDs...>
    local ep=$1 dir=$2 tid=$3 file=$4 label=$5 t; shift 5
    t=$(head -1 "$dir/$file" | sed 's/^# //')
    num[$tid]=$(gh api $R/issues -f title="$t" -F body=@"$dir/$file" -f "labels[]=$label" --jq .number)
    echo "$tid #${num[$tid]}"
    gh api -X POST $R/issues/$ep/sub_issues -F sub_issue_id="$(id "${num[$tid]}")" >/dev/null || echo "sub-issue link failed for $tid"
    for b in "$@"; do
        gh api -X POST $R/issues/${num[$tid]}/dependencies/blocked_by -F issue_id="$(id "${num[$b]}")" >/dev/null || echo "blocked_by $tid<-$b failed"
    done
}

D=.work/tickets/review-fixes
e1=$(epic "Epic: review fixes before submission" \
    "Bugs found in the 2026-12-12 review: operator ESTOP slot, cockpit cross-origin requests, stop_gen race, DNS outside the LLM deadline, realloc in the FIFO 80 loop. Tickets T-24 to T-28 in .work/tickets/review-fixes.")
echo "epic review-fixes #$e1"
mk "$e1" $D T-24 24-T-24-estop-overflow-slot.md bug
mk "$e1" $D T-25 25-T-25-cockpit-origin-host.md bug
mk "$e1" $D T-26 26-T-26-chat-drive-after-estop.md bug
mk "$e1" $D T-27 27-T-27-dns-inside-deadline.md bug
mk "$e1" $D T-28 28-T-28-csv-buffer-no-realloc.md bug

D=.work/tickets/gd4-docs
e2=$(epic "Epic: GĐ4 docs and submission evidence" \
    "README for judges, threat model, architecture page and diagram, codelab, Devpost and video drafts, README Results from the QNX runs. Tickets T-29 to T-33 in .work/tickets/gd4-docs.")
echo "epic gd4-docs #$e2"
mk "$e2" $D T-29 29-T-29-readme-submission.md task
mk "$e2" $D T-30 30-T-30-architecture-doc.md task T-29
mk "$e2" $D T-31 31-T-31-codelab.md task T-30
mk "$e2" $D T-32 32-T-32-submission-drafts.md task T-30
mk "$e2" $D T-33 33-T-33-qnx-evidence.md task T-29
