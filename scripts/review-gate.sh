#!/usr/bin/env bash
# 审查门控：输出稳定指纹；没有变化时定时任务不会唤醒代理。
# 指纹包含：未合并 PR 的头提交与检查状态、队列长度、失败任务数、未关闭的 issue。
set -euo pipefail
REPO="${HUIXIN_REPO:-$HOME/dev/huixin-ime}"
cd "$REPO" 2>/dev/null || exit 0
R="Antruly/huixin-ime"
export GH_REPO="$R"

count() { if [ -f "$1" ]; then wc -l <"$1" | tr -d ' '; else echo 0; fi; }
queue=$(count .cc/queue.txt)
failed=$(count .cc/failed.txt)
prs=$(gh pr list -R "$R" --state open --json number --jq '.[].number' 2>/dev/null || true)

if [ -z "$prs" ]; then
  pr_state="none"
else
  pr_state=""
  for n in $prs; do
    info=$(gh pr view "$n" -R "$R" --json number,headRefOid,mergeStateStatus \
      --jq '"#\(.number):\(.headRefOid[0:7]):\(.mergeStateStatus)"' 2>/dev/null || echo "#$n:?:?")
    checks=$(gh pr view "$n" -R "$R" --json statusCheckRollup \
      --jq '[.statusCheckRollup[] | (.conclusion // .state // "?")] | sort | join(",")' 2>/dev/null || echo "?")
    pr_state="$pr_state$info:$checks "
  done
fi

issues=$(gh issue list -R "$R" --state open --json number --jq '[.[].number] | sort | join(",")' 2>/dev/null || echo "")

echo "queue=$queue failed=$failed prs=[${pr_state% }] issues=[$issues]"
