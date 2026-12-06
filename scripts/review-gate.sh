#!/usr/bin/env bash
# 审查门控：输出稳定指纹；没有变化时定时任务不会唤醒代理。
set -euo pipefail
R="Antruly/huixin-ime"
export GH_REPO="$R"

prs=$(gh pr list -R "$R" --state open --json number --jq '.[].number' 2>/dev/null || true)
if [ -z "$prs" ]; then
  echo "no-open-pr"
  exit 0
fi

for n in $prs; do
  info=$(gh pr view "$n" -R "$R" --json number,headRefOid,mergeStateStatus \
    --jq '"#\(.number) \(.headRefOid[0:7]) \(.mergeStateStatus)"' 2>/dev/null || echo "#$n unknown")
  checks=$(gh pr view "$n" -R "$R" --json statusCheckRollup \
    --jq '[.statusCheckRollup[] | (.conclusion // .state // "?")] | sort | join(",")' 2>/dev/null || echo "?")
  echo "$info checks=$checks"
done
