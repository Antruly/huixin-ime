#!/usr/bin/env bash
# 单任务执行器：取队头 → 编码代理 → 构建（失败则带着报错让它修，最多 3 轮）→ 提交 → 开 PR。
# 由 driver.sh 循环调用；也可以手动跑一次。
# 失败一律出队并写 .cc/failed.txt，不重试、不碰 main。
set -euo pipefail

REPO="${HUIXIN_REPO:-$HOME/dev/huixin-ime}"
GH_REPO_NAME="Antruly/huixin-ime"
cd "$REPO"
export GH_REPO="$GH_REPO_NAME"

QUEUE=".cc/queue.txt"
STATE=".cc/state.json"
mkdir -p .cc/logs .cc/blocked

state() { # state <phase> <task> <issue> <branch> <pr> <note>
  printf '{"phase":"%s","task":"%s","issue":"%s","branch":"%s","pr":"%s","note":"%s","ts":"%s"}\n' \
    "$1" "$2" "$3" "$4" "$5" "$6" "$(date -Is)" >"$STATE"
}

# 出队只删「这一单」那一行，不删队头。队列随时可能被补单/重排：
# 正在跑的是 A，队头已经换成 B，按行号删就会把 B 一起删掉、任务凭空消失
# （b34 被 b35 的失败带走过）。按首字段精确匹配。
drop_queue_line() { # drop_queue_line <task>
  local t="$1" tmp
  [ -s "$QUEUE" ] || return 0
  tmp=$(mktemp)
  awk -F'|' -v t="$t" '!done && $1==t {done=1; next} {print}' "$QUEUE" >"$tmp"
  cat "$tmp" >"$QUEUE"
  rm -f "$tmp"
}

fail() { # fail <task> <issue> <subject> <reason> <log>
  local task="$1" issue="$2" subject="$3" reason="$4" log="${5:-}"
  drop_queue_line "$task"
  printf '%s\t%s\t%s\t%s\t%s\n' "$task" "$issue" "$subject" "$reason" "$log" >>.cc/failed.txt
  state "failed" "$task" "$issue" "" "" "$reason"
  printf '会心开发中断：%s 失败（%s）。已出队，原因见 .cc/failed.txt。\n' "$task" "$reason"
  exit 0
}

[ -s "$QUEUE" ] || exit 0

queue_line=$(head -1 "$QUEUE")
IFS='|' read -r task issue subject <<<"$queue_line"
task=$(echo "$task" | xargs); issue=$(echo "$issue" | xargs); subject=$(echo "$subject" | xargs)

# 队列格式是 任务文件|issue 号|提交标题。少了分隔符会把整行当文件名，
# 任务单永远找不到，白烧一次代理。
if [ -z "$issue" ]; then
  fail "$task" "$issue" "$subject" "队列行缺少 | 分隔符（应为 任务文件|issue 号|提交标题）"
fi

# issue 已关说明这个任务已经做完了（多半是重复入队），不要再烧一轮代理。
issue_state=$(gh issue view "$issue" -R "$GH_REPO_NAME" --json state -q .state 2>/dev/null || true)
if [ "$issue_state" = "CLOSED" ]; then
  drop_queue_line "$task"
  state "skipped" "$task" "$issue" "" "" "issue 已关闭"
  printf '会心开发跳过：%s 对应的 issue #%s 已关闭，出队不重跑。\n' "$task" "$issue"
  exit 0
fi

# .cc/ 下是运行态（队列、状态、日志），不算工作区改动。
if [ -n "$(git status --porcelain -- . ':(exclude).cc')" ]; then
  fail "$task" "$issue" "$subject" "工作区有未提交改动"
fi

BASE_BRANCH="${HUIXIN_BASE_BRANCH:-main}"
git fetch -q origin
git switch -q "$BASE_BRANCH" 2>/dev/null || git switch -q -c "$BASE_BRANCH" origin/main
git reset -q --hard origin/main || fail "$task" "$issue" "$subject" "$BASE_BRANCH 无法同步 origin/main"

# 任务单可能刚随某个 PR 合进 origin/main，必须先更新再判定是否存在；
# 顺序反了会把刚合入的任务误判成「任务文件不存在」。
TASKFILE=".cc/${task}"
[ -f "$TASKFILE" ] || fail "$task" "$issue" "$subject" "任务文件不存在（origin/main 已更新后仍缺）"

# 多个任务共用一个阶段 issue 时，只有最后一个能关它。任务单写 `closes: no`
# 就只引用不关闭；否则合并即关 issue。
# 判定在任务单全文里找，不要求独占一行——任务单常把 `closes: no` 写在标题括号里。
closes_word="Closes"
if grep -qE 'closes:[[:space:]]*no([^[:alnum:]]|$)' "$TASKFILE"; then
  closes_word="Refs"
fi

ts=$(date +%m%d%H%M%S)
branch="task/${task%.md}-${ts}"
while git show-ref --verify --quiet "refs/heads/$branch"; do ts="${ts}x"; branch="task/${task%.md}-${ts}"; done
git switch -q -c "$branch"
state "coding" "$task" "$issue" "$branch" "" ""

log=".cc/logs/cc-${task}-${ts}.log"
set +e
timeout 2700 claude -p "$(cat "$TASKFILE")" \
  --allowedTools "Read,Write,Edit,Bash" \
  --max-turns 200 \
  --output-format stream-json --verbose >"$log" 2>&1
set -e

# 只认 .cc 之外的改动：任务单、队列、日志都在 .cc 里，主工作区多一份
# 下一单的未跟踪任务单（driver 入队时会落地）不该被当成「代理干过活」。
if [ -z "$(git status --porcelain -- . ':(exclude).cc')" ]; then
  git switch -q "$BASE_BRANCH"
  fail "$task" "$issue" "$subject" "代理未产出改动" "$log"
fi

# ---- 构建门禁 + 交付自检 + 纠错回环 ----
# 构建绿了也可能是假绿：新文件没注册进 CMakeLists、VERSION 没动，都算没做完。
build_log=""
for attempt in 1 2 3; do
  build_log=".cc/logs/build-${task}-${ts}-${attempt}.log"
  gate_log=".cc/logs/gate-${task}-${ts}-${attempt}.log"
  if ./scripts/build.sh >"$build_log" 2>&1; then
    if ./scripts/check-delivery.sh origin/main >"$gate_log" 2>&1; then
      break
    fi
    { echo; echo "[交付自检]"; cat "$gate_log"; } >>"$build_log"
  fi
  if [ "$attempt" -eq 3 ]; then
    tail -20 "$build_log" >&2
    # 把半成品留在任务分支上，工作区回干净的 main。
    # 不这样做的话，下一个任务一开跑就撞「工作区有未提交改动」，整条队列卡死。
    git add -A >/dev/null 2>&1 || true
    # .cc/ 里只有运行态不进库；本单任务单是仓库内容，失败分支也要留着，
    # 但别人的任务单不许顺带。
    git reset -q -- .cc >/dev/null 2>&1 || true
    git add -- ".cc/$task" >/dev/null 2>&1 || true
    git commit -q -m "wip: ${task} 构建失败时的半成品（未完成，勿合）" >/dev/null 2>&1 || true
    git switch -q "$BASE_BRANCH"
    fail "$task" "$issue" "$subject" "构建或交付自检未过（3 轮）" "$build_log"
  fi
  state "fixing" "$task" "$issue" "$branch" "" "build-attempt-${attempt}"
  errs=$(tail -40 "$build_log")
  set +e
  timeout 1200 claude -p "构建失败或交付自检未过，下面是 ./scripts/build.sh 的输出。只修编译/链接与自检报的问题（新文件注册进 CMakeLists、VERSION 升第三位、缺的 docs/verification 验收文档），不要改需求、不要动允许范围之外的文件。修完确保 ./scripts/build.sh 与 ./scripts/check-delivery.sh origin/main 都通过。

${errs}" --allowedTools "Read,Write,Edit,Bash" --max-turns 60 --continue \
    --output-format stream-json --verbose >>"$log" 2>&1
  set -e
done

# ---- 提交 ----
msg=$(mktemp)
{
  echo "$subject"
  echo
  echo "${closes_word} #${issue}"
  echo
  echo "验证：./scripts/build.sh 通过。"
  echo
  grep -E "Built target|Linking" "$build_log" | tail -2 || true
} >"$msg"
git add -A
# .cc/ 里只有运行态不进库；本单任务单是仓库内容，必须随 PR 提交。
# 先整体 reset 再只加本单那一份：主工作区常留着下一单的任务单，
# 顺带提交会把它带进别人的 PR（PR #309 就是这么变成空包的）。
git reset -q -- .cc
git add -- ".cc/$task" >/dev/null 2>&1 || true
# 代理可能一条改动都没产出（任务已完成、文件已存在、或它空转）。这时 `git commit`
# 会以 1 退出，`set -e` 直接把脚本带走，队列行不删、failed.txt 也不写，driver 下一轮
# 又捞到同一行，成了每两分钟烧一次代理的死循环（#170 就是这么冒出来的重复 PR）。
# 必须先判空再提交，走 fail 出队。
if git diff --cached --quiet; then
  git switch -q "$BASE_BRANCH"
  fail "$task" "$issue" "$subject" "代理未产出改动（工作区无改动）" "$log"
fi
git commit -q -F "$msg"
sha=$(git rev-parse --short HEAD)

if ! git push -q -u origin "$branch" 2>/dev/null; then
  git push -q -u https://github.com/Antruly/huixin-ime.git "$branch"
fi

# ---- 开 PR ----
# 正文必须能独立看懂：审查打回 PR #138 就是因为正文只有 Built target 行。
# 验收文档里的「原始输出」整段搬进正文，命令、探针逐行结果、回放与 check-deb 都带上。
# 任务单是 task-b7.md，验收文档是 docs/verification/b7.md：去掉 task- 前缀再拼。
vdoc_name="${task##*/}"
vdoc_name="${vdoc_name#task-}"
vdoc="docs/verification/${vdoc_name%.md}.md"
body=$(mktemp)
{
  echo "${closes_word} #${issue}"
  echo
  echo "## 改了什么"
  echo
  echo "$subject"
  echo
  echo "## 验证"
  echo
  echo '### 构建日志末尾'
  echo
  echo '```'
  tail -8 "$build_log"
  echo '```'
  if [ -f "$vdoc" ]; then
    echo
    echo "### \`$vdoc\` 的原始输出"
    echo
    awk '
      /^## 3[. ]/ { show = 1 }
      /^## 4[. ]/ { show = 0 }
      show {
        # 整段嵌进「## 验证」下，标题降一级。
        if ($0 ~ /^#+ /) print "#" $0; else print
      }
    ' "$vdoc"
  else
    echo
    echo "缺 \`$vdoc\`：没有验收记录，交付不完整。"
  fi
  echo
  echo "## 调度信息"
  echo
  echo "- 任务：\`$task\`，分支 \`$branch\`，commit \`$sha\`"
  echo "- 运行日志：\`$log\`"
  echo "- 自动提交，**审查通过前不得视为完成**"
} >"$body"

url=$(gh pr create -R "$GH_REPO_NAME" --base main --head "$branch" \
  --title "$subject" --body-file "$body" 2>/dev/null | tail -1 || true)

drop_queue_line "$task"
git switch -q "$BASE_BRANCH"
state "pr-open" "$task" "$issue" "$branch" "${url:-}" "waiting-review"

printf '会心开发：%s 已提交，PR 待审 —— %s\n' "$task" "${url:-（PR 创建失败，分支 $branch）}"
