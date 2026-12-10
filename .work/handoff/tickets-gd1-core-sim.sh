#!/usr/bin/env bash
# Creates the gd1-core-sim epic and its tickets on GitHub. Run from the repo root.
set -euo pipefail
R=repos/nhhthong/qnx-agentguard
B=.work/handoff/bodies-gd1-core-sim
for l in epic:5319e7 feature:0e8a16 task:c5def5 spike:fbca04; do gh api $R/labels -f name=${l%%:*} -f color=${l##*:} >/dev/null 2>&1 || true; done
epic=$(gh api $R/issues -f title="Epic: GĐ0+GĐ1 core C, simulator and QNX processes" -F body=@$B/epic.md -f "labels[]=epic" --jq .number)
echo "epic #$epic"
sed "s/#EPIC/#$epic/" $B/T-1.md > $B/T-1.final.md
t1=$(gh api $R/issues -f title="T-1: Repo scaffold with the vehicle model and safety envelope" -F body=@$B/T-1.final.md -f "labels[]=feature" --jq .number); echo "T-1 #$t1"
gh api -X POST $R/issues/$epic/sub_issues -F sub_issue_id=$(gh api $R/issues/$t1 --jq .id) >/dev/null || echo "sub-issue link failed for T-1"
sed "s/#EPIC/#$epic/" $B/T-2.md > $B/T-2.final.md
t2=$(gh api $R/issues -f title="T-2: Latency histogram and the controller with PI mutex" -F body=@$B/T-2.final.md -f "labels[]=feature" --jq .number); echo "T-2 #$t2"
gh api -X POST $R/issues/$epic/sub_issues -F sub_issue_id=$(gh api $R/issues/$t2 --jq .id) >/dev/null || echo "sub-issue link failed for T-2"
gh api -X POST $R/issues/$t2/dependencies/blocked_by -F issue_id=$(gh api $R/issues/$t1 --jq .id) >/dev/null || echo "blocked_by T-2<-T-1 failed"
sed "s/#EPIC/#$epic/" $B/T-3.md > $B/T-3.final.md
t3=$(gh api $R/issues -f title="T-3: safety_ctrl for QNX, checked with stub headers" -F body=@$B/T-3.final.md -f "labels[]=feature" --jq .number); echo "T-3 #$t3"
gh api -X POST $R/issues/$epic/sub_issues -F sub_issue_id=$(gh api $R/issues/$t3 --jq .id) >/dev/null || echo "sub-issue link failed for T-3"
gh api -X POST $R/issues/$t3/dependencies/blocked_by -F issue_id=$(gh api $R/issues/$t2 --jq .id) >/dev/null || echo "blocked_by T-3<-T-2 failed"
sed "s/#EPIC/#$epic/" $B/T-4.md > $B/T-4.final.md
t4=$(gh api $R/issues -f title="T-4: TCP line protocol parser, telemetry JSON and event ring" -F body=@$B/T-4.final.md -f "labels[]=feature" --jq .number); echo "T-4 #$t4"
gh api -X POST $R/issues/$epic/sub_issues -F sub_issue_id=$(gh api $R/issues/$t4 --jq .id) >/dev/null || echo "sub-issue link failed for T-4"
gh api -X POST $R/issues/$t4/dependencies/blocked_by -F issue_id=$(gh api $R/issues/$t1 --jq .id) >/dev/null || echo "blocked_by T-4<-T-1 failed"
sed "s/#EPIC/#$epic/" $B/T-5.md > $B/T-5.final.md
t5=$(gh api $R/issues -f title="T-5: agentd core, TCP server, keepalive and the agsim simulator" -F body=@$B/T-5.final.md -f "labels[]=feature" --jq .number); echo "T-5 #$t5"
gh api -X POST $R/issues/$epic/sub_issues -F sub_issue_id=$(gh api $R/issues/$t5 --jq .id) >/dev/null || echo "sub-issue link failed for T-5"
gh api -X POST $R/issues/$t5/dependencies/blocked_by -F issue_id=$(gh api $R/issues/$t2 --jq .id) >/dev/null || echo "blocked_by T-5<-T-2 failed"
gh api -X POST $R/issues/$t5/dependencies/blocked_by -F issue_id=$(gh api $R/issues/$t4 --jq .id) >/dev/null || echo "blocked_by T-5<-T-4 failed"
sed "s/#EPIC/#$epic/" $B/T-6.md > $B/T-6.final.md
t6=$(gh api $R/issues -f title="T-6: Simulated attacks and crash_self restart in agsim" -F body=@$B/T-6.final.md -f "labels[]=feature" --jq .number); echo "T-6 #$t6"
gh api -X POST $R/issues/$epic/sub_issues -F sub_issue_id=$(gh api $R/issues/$t6 --jq .id) >/dev/null || echo "sub-issue link failed for T-6"
gh api -X POST $R/issues/$t6/dependencies/blocked_by -F issue_id=$(gh api $R/issues/$t5 --jq .id) >/dev/null || echo "blocked_by T-6<-T-5 failed"
sed "s/#EPIC/#$epic/" $B/T-7.md > $B/T-7.final.md
t7=$(gh api $R/issues -f title="T-7: agentd for QNX with ability lock, devctl backend and the 5 real attacks" -F body=@$B/T-7.final.md -f "labels[]=feature" --jq .number); echo "T-7 #$t7"
gh api -X POST $R/issues/$epic/sub_issues -F sub_issue_id=$(gh api $R/issues/$t7 --jq .id) >/dev/null || echo "sub-issue link failed for T-7"
gh api -X POST $R/issues/$t7/dependencies/blocked_by -F issue_id=$(gh api $R/issues/$t3 --jq .id) >/dev/null || echo "blocked_by T-7<-T-3 failed"
gh api -X POST $R/issues/$t7/dependencies/blocked_by -F issue_id=$(gh api $R/issues/$t6 --jq .id) >/dev/null || echo "blocked_by T-7<-T-6 failed"
