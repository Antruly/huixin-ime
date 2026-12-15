#!/usr/bin/env bash
# 生成 PR 正文：pr-body.sh <任务单路径> <构建日志路径> <issue号> [Closes|Refs]
# 正文打到 stdout，由 supervisor.sh 交给 `gh pr create --body-file`。
# 续轮单（task-b136-r2.md）的验收记录在上一轮同名文档（b136.md），找不到第一段名再退回一轮。
# 可选参数 --task/--branch/--commit/--run-log 用于「调度信息」一节。
set -uo pipefail

task_file=""
build_log=""
issue=""
closes_word=""
sched_task=""
sched_branch=""
sched_commit=""
sched_log=""
while [ "$#" -gt 0 ]; do
    case "$1" in
        --task) sched_task="${2:-}"; shift 2 ;;
        --branch) sched_branch="${2:-}"; shift 2 ;;
        --commit) sched_commit="${2:-}"; shift 2 ;;
        --run-log) sched_log="${2:-}"; shift 2 ;;
        --*)
            echo "未知参数：$1" >&2
            exit 2
            ;;
        *)
            if [ -z "$task_file" ]; then
                task_file="$1"
            elif [ -z "$build_log" ]; then
                build_log="$1"
            elif [ -z "$issue" ]; then
                issue="$1"
            elif [ -z "$closes_word" ]; then
                closes_word="$1"
            else
                echo "多余参数：$1" >&2
                exit 2
            fi
            shift
            ;;
    esac
done
closes_word="${closes_word:-Closes}"
case "$closes_word" in
    Closes|Refs) ;;
    *)
        echo "用法：$0 <任务单路径> <构建日志路径> <issue号> [Closes|Refs]" >&2
        echo "第四参数只能是 Closes 或 Refs（缺省 Closes），收到：$closes_word" >&2
        exit 2
        ;;
esac
if [ -z "$task_file" ] || [ -z "$build_log" ] || [ -z "$issue" ]; then
    echo "用法：$0 <任务单路径> <构建日志路径> <issue号> [Closes|Refs] [--task T --branch B --commit C --run-log L]" >&2
    exit 2
fi

sched_task="${sched_task:-$task_file}"
sched_log="${sched_log:-$build_log}"

# subject 取任务单标题：去掉 `# 任务：` 与末尾括号里的任务名；取不到就用文件名。
task_name="${task_file##*/}"
subject=$(head -1 "$task_file" 2>/dev/null | sed -e 's/^# 任务：//' -e 's/[（(][^（）()]*[）)][[:space:]]*$//')
subject=$(printf '%s' "$subject" | sed -e 's/[[:space:]]*$//')
[ -n "$subject" ] || subject="$task_name"

# 验收文档名：先按任务文件名推；不存在再退一轮（去掉末尾 -rN）。
stem="${task_name#task-}"
stem="${stem%.md}"
vdoc="docs/verification/${stem}.md"
if [ ! -f "$vdoc" ] && [[ "$stem" =~ -r[0-9][0-9]*$ ]]; then
    vdoc="docs/verification/${stem%-r*}.md"
fi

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
    # `## 3` → `## 4` 整段搬入，标题降一级：验收文档的 `## 3.` 变成 `### 3.`，
    # 其余 `### 3.N` 变 `#### 3.N`，不重写内容。
    awk '
      /^## 3[. ]/ { show = 1 }
      /^## 4[. ]/ { show = 0 }
      show {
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
echo "- 任务：\`$sched_task\`，分支 \`${sched_branch:-（未给）}\`，commit \`${sched_commit:-（未给）}\`"
echo "- 运行日志：\`$sched_log\`"
echo "- 自动提交，**审查通过前不得视为完成**"
