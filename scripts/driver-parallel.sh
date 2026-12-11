#!/usr/bin/env bash
# 并行调度：N 个工位各跑一个任务；PR 有检查全绿的就合掉。
# 用法: driver-parallel.sh [并发数，默认 2]
set -uo pipefail
BASE="${HUIXIN_REPO:-$HOME/dev/huixin-ime}"
N="${1:-2}"
export GH_REPO="Antruly/huixin-ime"
cd "$BASE" || exit 1
mkdir -p .cc/logs .cc/merged

exec 8>/tmp/huixin-driver-parallel.lock
flock -n 8 || exit 0

log() { printf '%s %s\n' "$(date '+%F %T')" "$*" | tee -a .cc/logs/parallel.log; }

while true; do
  # 1) 合并：检查全绿的 PR 直接合，不占工位
  for pr in $(gh pr list --state open --json number --jq '.[].number' 2>/dev/null); do
    [ -f ".cc/merged/$pr" ] && continue
    # 先看审查放行标签，再谈 CI 状态；打回的 PR 永远不带这个标签。
    reviewed=$(gh pr view "$pr" --json labels \
      --jq "[.labels[].name] | index(\"review-passed\") != null" 2>/dev/null || echo "")
    [ "$reviewed" = "true" ] || continue
    st=$(gh pr view "$pr" --json mergeStateStatus --jq .mergeStateStatus 2>/dev/null || echo "")
    if [ "$st" = "CLEAN" ]; then
      ./scripts/merge-pr.sh "$pr" >>.cc/logs/merge.log 2>&1 && touch ".cc/merged/$pr"
    fi
  done

  # 2) 派活：有空闲工位且有任务就起
  if [ -s .cc/queue.txt ]; then
    for i in $(seq 1 "$N"); do
      if ! flock -n "/tmp/huixin-slot$i.lock" true 2>/dev/null; then continue; fi
      # 上面的探测会释放锁；真正占锁在 worker 里
      if ! pgrep -f "worker.sh $i" >/dev/null 2>&1; then
        log "slot$i <- $(head -1 .cc/queue.txt)"
        nohup ./scripts/worker.sh "$i" >>".cc/logs/worker$i.log" 2>&1 &
      fi
    done
  fi
  sleep 30
done
