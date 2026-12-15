#!/usr/bin/env bash
# 一条命令出全套度量原始输出，写进一份 Markdown。
#   --log <jsonl>           回放日志，缺省 ~/.local/share/qingjian/records/input-log.jsonl
#   --weights-root <dir>    学习根（含 learning/weights.tsv），缺省按 platform.h 规则解析
#   --out <md>              输出文件，缺省 build/measure.md
#   --keys <file>           24 键清单，缺省 tests/smoke/keys.txt
# 退出码：0 全过；1 有步骤失败（末尾写 MEASURE_FAILED=<步骤名>）；2 环境或数据缺失。
# 权重一律现场生成到临时目录，回放只用临时目录，跑前跑后核对真实 weights.tsv 的 md5。
set -uo pipefail

cd "$(dirname "$0")/.."

log_path=""
weights_root=""
out_path="build/measure.md"
keys_path="tests/smoke/keys.txt"

usage() {
    echo "用法: $0 [--log <jsonl>] [--weights-root <dir>] [--out <md>] [--keys <file>]" >&2
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --log) log_path=${2:-}; shift 2 || { usage; exit 2; } ;;
        --log=*) log_path=${1#*=}; shift ;;
        --weights-root) weights_root=${2:-}; shift 2 || { usage; exit 2; } ;;
        --weights-root=*) weights_root=${1#*=}; shift ;;
        --out) out_path=${2:-}; shift 2 || { usage; exit 2; } ;;
        --out=*) out_path=${1#*=}; shift ;;
        --keys) keys_path=${2:-}; shift 2 || { usage; exit 2; } ;;
        --keys=*) keys_path=${1#*=}; shift ;;
        -h|--help) usage; exit 0 ;;
        *) usage; exit 2 ;;
    esac
done

# 学习根：$XDG_DATA_HOME/huixin，缺省 ~/.local/share/huixin（src/core/platform.h:11）。
if [ -z "$weights_root" ]; then
    if [ -n "${XDG_DATA_HOME:-}" ]; then
        weights_root="$XDG_DATA_HOME/huixin"
    else
        weights_root="${HOME}/.local/share/huixin"
    fi
fi
if [ -z "$log_path" ]; then
    log_path="${HOME}/.local/share/qingjian/records/input-log.jsonl"
fi

missing() {
    echo "measure: 缺 $1" >&2
    exit 2
}

# 开跑前的缺件一律单行诊断、退出 2。
for path in "$log_path" "$weights_root/learning/weights.tsv" "$keys_path"; do
    if [ ! -r "$path" ]; then
        missing "$path"
    fi
done
if ! git rev-parse HEAD >/dev/null 2>&1; then
    missing "git rev-parse HEAD"
fi
for path in VERSION /proc/pressure/cpu /proc/pressure/io; do
    if [ ! -r "$path" ]; then
        missing "$path"
    fi
done
if ! command -v uptime >/dev/null 2>&1; then
    missing "uptime"
fi

version=$(cat VERSION)
head_rev=$(git rev-parse HEAD)

# 导入源优先用学习根下的 learning；只有会心自己的权重表时退回旧品牌目录
# （user-choices.tsv 还在 qingjian 下）。这一步只读，不写真实学习表。
import_from="$weights_root/learning"
import_note="import_from=<weights-root>/learning"
if [ ! -f "$import_from/user-choices.tsv" ]; then
    legacy="$(dirname "$log_path")/../learning"
    if [ -f "$legacy/user-choices.tsv" ]; then
        import_from=$(cd "$legacy" && pwd)
        import_note="import_from_fallback=1（<weights-root>/learning 下没有 user-choices.tsv，退回旧品牌目录）"
    fi
fi

weights_file="$weights_root/learning/weights.tsv"
weights_md5_before=$(md5sum "$weights_file" | cut -d' ' -f1)

out_dir=$(dirname "$out_path")
mkdir -p "$out_dir" || missing "$out_dir"
: > "$out_path" || missing "$out_path"

# 临时目录落在工作区内，命令行回显是相对路径，不把 $TMPDIR 真名带进 --out。
# 收尾统一把家目录换成 ~：只改 --out，不改原始 stdout；数字 / 指纹不动。
# 声明行只由成功路径追加，失败时末行仍是 MEASURE_FAILED=。
mkdir -p build || missing build
work=$(mktemp -d "build/measure-work.XXXXXX") || missing "mktemp -d"
redact_paths() {
    [ -f "$out_path" ] || return 0
    [ -s "$out_path" ] || return 0
    if [ -n "${HOME:-}" ]; then
        sed -i "s|${HOME}/|~/|g" "$out_path"
    fi
}
cleanup() {
    redact_paths
    rm -rf "$work"
}
trap cleanup EXIT

full_report="build/measure-full.tsv"
holdout_report="build/measure-holdout.tsv"
deb_path="build/huixin-ime_${version}_amd64.deb"

step=0
next_section() {
    step=$((step + 1))
    printf '#### 3.%d %s\n\n' "$step" "$1" >> "$out_path"
}

begin_fence() {
    printf '```text\n' >> "$out_path"
}

end_fence() {
    printf '```\n\n' >> "$out_path"
}

fail_step() {
    printf 'MEASURE_FAILED=%s\n' "$1" >> "$out_path"
    echo "measure: 失败 $1（见 $out_path）" >&2
    exit 1
}

# run_step <步骤名> <一节标题> <允许 gate 退出码 0|1> <命令...>
# 原始输出进围栏，不裁剪、不重排；只有顶层 step 失败才算失败。
run_step() {
    local slug=$1
    local title=$2
    local gate_ok=$3
    shift 3
    next_section "$title"
    begin_fence
    printf '$ %s\n' "$*" >> "$out_path"
    local tmp
    tmp=$(mktemp "${TMPDIR:-/tmp}/measure-step.XXXXXX") || fail_step "$slug"
    echo "measure: $slug ..." >&2
    local started=$SECONDS
    "$@" >> "$tmp" 2>&1
    local status=$?
    cat "$tmp" >> "$out_path"
    printf 'exit=%d\n' "$status" >> "$out_path"
    end_fence
    echo "measure: $slug exit=$status ($((SECONDS - started))s)" >&2
    if [ "$status" -ne 0 ]; then
        # 性能门槛按记录项处理：gate=0 时进程退出 1，末行仍有 worst_p99=。
        if [ "$gate_ok" = "1" ] && grep -q '^worst_p99=' "$tmp"; then
            rm -f "$tmp"
            return 0
        fi
        rm -f "$tmp"
        fail_step "$slug"
    fi
    rm -f "$tmp"
}

# 3.1 开跑前环境：版本、负载、两份数据的大小 / 行数 / md5。
next_section "env：开跑前环境"
begin_fence
printf '$ git rev-parse HEAD\n%s\n\n' "$head_rev" >> "$out_path"
printf '$ cat VERSION\n%s\n\n' "$version" >> "$out_path"
printf '$ uptime\n' >> "$out_path"
uptime >> "$out_path" 2>&1
printf '\n$ cat /proc/pressure/cpu /proc/pressure/io\n' >> "$out_path"
cat /proc/pressure/cpu /proc/pressure/io >> "$out_path" 2>&1
printf '\n$ wc -c %s %s\n' "$log_path" "$weights_file" >> "$out_path"
wc -c "$log_path" "$weights_file" >> "$out_path" 2>&1
printf '\n$ wc -l %s %s\n' "$log_path" "$weights_file" >> "$out_path"
wc -l "$log_path" "$weights_file" >> "$out_path" 2>&1
printf '\n$ md5sum %s %s\n' "$log_path" "$weights_file" >> "$out_path"
md5sum "$log_path" "$weights_file" >> "$out_path" 2>&1
printf '\nweights_root=%s\nimport_from=%s\n%s\n' \
    "$weights_root" "$import_from" "$import_note" >> "$out_path"
printf 'exit=0\n' >> "$out_path"
end_fence

run_step build "build：./scripts/build.sh" 0 ./scripts/build.sh
run_step import "import：huixin-import 到临时目录" 0 \
    ./build/huixin-import --from "$import_from" --to "$work"
run_step replay-full "replay full：--mode full --weights-dir <临时目录>" 0 \
    ./build/huixin-replay --log "$log_path" --mode full --weights-dir "$work" \
    --report "$full_report"
run_step holdout "holdout：同一权重 --holdout 0.2" 0 \
    ./build/huixin-replay --log "$log_path" --mode full --holdout 0.2 \
    --weights-dir "$work" --report "$holdout_report"
run_step perf "perf：--repeat 3（gate=0 只记录，不算失败）" 1 \
    ./build/huixin-perf-probe --log "$log_path" --repeat 3
run_step session "session：--cases tests/session/cases.tsv" 0 \
    ./build/huixin-session-probe --cases tests/session/cases.tsv
run_step retype-audit "retype 审计：--retype-audit" 0 \
    ./build/huixin-replay --log "$log_path" --retype-audit

# 24 键逐个取指纹。失败不静默：任一探针非零就判本节失败。
next_section "keys：24 键逐个 --keys | md5sum"
begin_fence
printf '$ while read -r k; do printf "%%s\\t%%s\\n" "$k" "$(./build/huixin-probe --keys "$k" | md5sum | cut -d" " -f1)"; done < %s\n' \
    "$keys_path" >> "$out_path"
keys_tmp=$(mktemp "${TMPDIR:-/tmp}/measure-keys.XXXXXX") || fail_step keys
probe_tmp=$(mktemp "${TMPDIR:-/tmp}/measure-probe.XXXXXX") || fail_step keys
keys_status=0
while IFS= read -r key || [ -n "$key" ]; do
    [ -n "$key" ] || continue
    ./build/huixin-probe --keys "$key" > "$probe_tmp" 2>/dev/null
    probe_status=$?
    if [ "$probe_status" -ne 0 ]; then
        keys_status=$probe_status
    fi
    fingerprint=$(md5sum "$probe_tmp" | cut -d' ' -f1)
    printf '%s\t%s\n' "$key" "$fingerprint" >> "$keys_tmp"
done < "$keys_path"
rm -f "$probe_tmp"
cat "$keys_tmp" >> "$out_path"
key_count=$(wc -l < "$keys_tmp")
block_md5=$(md5sum "$keys_tmp" | cut -d' ' -f1)
printf 'keys_total=%s block_md5=%s\n' "$key_count" "$block_md5" >> "$out_path"
if [ "$keys_status" -ne 0 ]; then
    printf 'exit=%d\n' "$keys_status" >> "$out_path"
else
    printf 'exit=0\n' >> "$out_path"
fi
end_fence
rm -f "$keys_tmp"
if [ "$keys_status" -ne 0 ] || [ "$key_count" -eq 0 ]; then
    fail_step keys
fi

run_step deb "deb：./scripts/build.sh --deb" 0 ./scripts/build.sh --deb
run_step check-deb "check-deb：${deb_path}" 0 ./scripts/check-deb.sh "$deb_path"

# 3.12 收尾：真实学习表必须原封不动。
next_section "closing：真实 weights.tsv 跑前跑后 md5"
begin_fence
weights_md5_after=$(md5sum "$weights_file" | cut -d' ' -f1)
same=0
[ "$weights_md5_before" = "$weights_md5_after" ] && same=1
printf 'weights_file=%s\nweights_md5_before=%s\nweights_md5_after=%s\nsame=%d\n' \
    "$weights_file" "$weights_md5_before" "$weights_md5_after" "$same" >> "$out_path"
printf 'exit=0\n' >> "$out_path"
end_fence
if [ "$same" -ne 1 ]; then
    fail_step weights-unchanged
fi

printf 'MEASURE_DONE=1\n' >> "$out_path"
printf 'paths_redacted=home->tilde\n' >> "$out_path"
redact_paths
trap - EXIT
rm -rf "$work"
echo "measure: ok -> $out_path"
exit 0
