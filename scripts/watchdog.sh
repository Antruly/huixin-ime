#!/usr/bin/env bash
# 看门狗：驱动进程掉了就拉起来。只在真的做了动作时输出（cron 侧静默）。
set -euo pipefail
REPO="${HUIXIN_REPO:-$HOME/dev/huixin-ime}"
cd "$REPO" || exit 0

[ -s .cc/queue.txt ] || exit 0

if pgrep -f "bash .*scripts/driver.sh" >/dev/null 2>&1; then
  exit 0
fi

mkdir -p .cc/logs
setsid nohup bash scripts/driver.sh >>.cc/logs/driver.log 2>&1 &
sleep 1
printf '会心开发：驱动未在运行，已重启（队列 %s 项待做）。\n' "$(wc -l <.cc/queue.txt)"
