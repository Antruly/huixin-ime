#!/usr/bin/env bash
# 一个并行工位：在自己的 worktree 里跑一次任务。
# 用法: worker.sh <slot>
# 队列是共享的（主仓库那份），取任务时加文件锁，取到就删，避免两个工位抢同一条。
set -uo pipefail

SLOT="${1:?slot}"
BASE="${HUIXIN_REPO:-$HOME/dev/huixin-ime}"
WT="${HUIXIN_SLOT_DIR:-$HOME/dev/huixin-ime-w$SLOT}"
BRANCH="slot/$SLOT"

mkdir -p "$(dirname "$WT")"
if [ ! -d "$WT/.git" ] && [ ! -f "$WT/.git" ]; then
  git -C "$BASE" worktree add -q -B "$BRANCH" "$WT" origin/main || exit 0
fi

# 同一个工位不并发
exec 9>"/tmp/huixin-slot$SLOT.lock"
flock -n 9 || exit 0

cd "$WT" || exit 0
mkdir -p .cc/logs

# 取任务：锁主仓库队列
line=$(flock -w 5 "$BASE/.cc/queue.lock" bash -c "
  if [ -s '$BASE/.cc/queue.txt' ]; then
    head -1 '$BASE/.cc/queue.txt'
    sed -i '1d' '$BASE/.cc/queue.txt'
  fi")
[ -n "${line:-}" ] || exit 0

# 把这一条写进本工位的队列，supervisor 照原样跑（它自己会出队）
printf '%s\n' "$line" > .cc/queue.txt
export HUIXIN_REPO="$WT" HUIXIN_BASE_BRANCH="$BRANCH" HUIXIN_SLOT="$SLOT"
exec "$BASE/scripts/supervisor.sh"
