#!/usr/bin/env bash
# 会心开发调度器：每次 tick 取一个任务，交给编码代理跑，构建通过后提交并开 PR。
# 设计约束：
#   - 一次只跑一个代理、一次只允许一个未合并 PR；
#   - 任何一步失败都不碰 main，也不静默吞掉：把任务移到 .cc/failed.txt 并打印原因；
#   - 没有可做的事时输出为空（cron 侧不打扰）。
set -euo pipefail

REPO="${HUIXIN_REPO:-$HOME/dev/huixin-ime}"
GH_REPO_NAME="Antruly/huixin-ime"
cd "$REPO"
export GH_REPO="$GH_REPO_NAME"

exec 9>/tmp/huixin-supervisor.lock
flock -n 9 || exit 0

QUEUE=".cc/queue.txt"
[ -s "$QUEUE" ] || exit 0

fail() { # fail <原因>
  local task="$1" issue="$2" subject="$3" reason="$4" log="${5:-}"
  sed -i '1d' "$QUEUE"
  printf '%s\t%s\t%s\t%s\t%s\n' "$task" "$issue" "$subject" "$reason" "$log" >> .cc/failed.txt
  printf '会心开发中断：%s 失败（%s）。任务已移出队列，见 .cc/failed.txt；分支和日志保留。\n' "$task" "$reason"
  exit 0
}

# 1. 已有代理在跑就等下一轮
if pgrep -f -- "--allowedTools Read,Write,Edit,Bash" >/dev/null 2>&1; then
  exit 0
fi

# 2. 有未合并 PR 就等（避免 PR 堆积）
open_prs=$(gh pr list -R "$GH_REPO_NAME" --state open --json number --jq 'length' 2>/dev/null || echo 0)
[ "$open_prs" = "0" ] || exit 0

IFS='|' read -r task issue subject < <(head -1 "$QUEUE")
task=$(echo "$task" | xargs); issue=$(echo "$issue" | xargs); subject=$(echo "$subject" | xargs)
TASKFILE=".cc/${task}"
[ -f "$TASKFILE" ] || fail "$task" "$issue" "$subject" "任务文件不存在"

# 3. 工作区必须干净
if [ -n "$(git status --porcelain)" ]; then
  fail "$task" "$issue" "$subject" "工作区有未提交改动"
fi

# 4. 同步 main
git fetch -q origin
git switch -q main
if ! git pull -q --ff-only; then
  fail "$task" "$issue" "$subject" "main 无法快进"
fi

ts=$(date +%m%d%H%M)
branch="task/${task}-${ts}"
git switch -q -c "$branch"

log="/tmp/huixin-cc-${task}-${ts}.log"
set +e
timeout 2400 claude -p "$(cat "$TASKFILE")" \
  --allowedTools "Read,Write,Edit,Bash" \
  --max-turns 150 \
  --output-format stream-json --verbose >"$log" 2>&1
set -e

if [ -z "$(git status --porcelain)" ]; then
  git switch -q main
  fail "$task" "$issue" "$subject" "代理未产出改动" "$log"
fi

# 5. 构建门禁
build_log="/tmp/huixin-build-${task}-${ts}.log"
if ! ./scripts/build.sh >"$build_log" 2>&1; then
  tail -15 "$build_log" >&2
  fail "$task" "$issue" "$subject" "构建失败" "$log"
fi

# 6. 提交（带证据）
msg=$(mktemp)
{
  echo "$subject"
  echo
  echo "Closes #${issue}"
  echo
  echo "验证：./scripts/build.sh 通过。"
  echo
  grep -E "Built target|Linking" "$build_log" | tail -2 || true
} >"$msg"
git add -A
git commit -q -F "$msg"
sha=$(git rev-parse --short HEAD)

# 7. 推送（镜像优先，失败退回直连）
if ! git push -q -u origin "$branch" 2>/dev/null; then
  git push -q -u https://github.com/Antruly/huixin-ime.git "$branch"
fi

# 8. 开 PR
body=$(mktemp)
{
  echo "Closes #${issue}"
  echo
  echo "## 改了什么"
  echo
  echo "$subject"
  echo
  echo "## 验证"
  echo
  echo '```'
  tail -8 "$build_log"
  echo '```'
  echo
  echo "## 调度信息"
  echo
  echo "- 任务：\`$task\`（分支 \`$branch\`，commit \`$sha\`）"
  echo "- 完整运行日志：本机 \`$log\`"
  echo "- 由开发调度器自动提交，**未合并前不得视作完成**"
} >"$body"

url=$(gh pr create -R "$GH_REPO_NAME" --base main --head "$branch" \
  --title "$subject" --body-file "$body" 2>/dev/null | tail -1)

# 9. 出队
sed -i '1d' "$QUEUE"
git switch -q main

printf '会心开发：%s 已完成，PR 待审 —— %s\n' "$task" "${url:-（PR 创建失败，见分支 $branch）}"
