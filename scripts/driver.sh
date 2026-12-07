#!/usr/bin/env bash
# 常驻开发循环：有任务且没有在飞的 PR 就干活，否则睡一会儿。
# 单实例（flock）。由 watchdog 在它死掉时重启。
set -uo pipefail

REPO="${HUIXIN_REPO:-$HOME/dev/huixin-ime}"
cd "$REPO" || exit 1
export GH_REPO="Antruly/huixin-ime"
mkdir -p .cc/logs

exec 9>/tmp/huixin-driver.lock
flock -n 9 || exit 0

log() { printf '%s %s\n' "$(date '+%F %T')" "$*"; }

while true; do
  # 有未合并 PR：等审查，不叠任务
  if [ "$(gh pr list --state open --json number --jq 'length' 2>/dev/null || echo 0)" != "0" ]; then
    sleep 60
    continue
  fi
  # 队列空：等新任务（审查任务会在阶段结束时写进来）
  if [ ! -s .cc/queue.txt ]; then
    sleep 120
    continue
  fi
  log "run $(head -1 .cc/queue.txt)"
  ./scripts/supervisor.sh 2>&1 | tee -a .cc/logs/driver.log
  sleep 10
done
