#!/usr/bin/env bash
# 性能干净基准：判窗口 → 干净才跑 huixin-perf-probe → 追加一行 perf/baseline.tsv。
# 用法:
#   scripts/perf-baseline.sh [--events N] [--seed N] [--wait-max S] [--dry-run]
#   --events    语料事件数，默认 200000，透传给 gen_perf_log.py
#   --seed      语料 seed，默认 20261215
#   --wait-max  等干净窗口的上限秒数，默认 1800
#   --dry-run   只打窗口判定，不跑探针，不写 baseline.tsv
# 退出码: 0 valid / 0 dry-run 空闲, 3 忙机或超时, 4 探针没跑满三轮, 2 参数或环境错。
set -euo pipefail
cd "$(dirname "$0")/.."

log_path=build/perf-log.jsonl
baseline=perf/baseline.tsv
events=200000
seed=20261215
wait_max=1800
dry_run=0

# 窗口阈值：cpu some avg10 / io full avg10 都不超过 5.00，
# loadavg1 不超过 0.05 × nproc。三个采样间隔 10 s，连续三次全过才算干净。
CPU_LIMIT=5.00
IO_LIMIT=5.00
LOAD_FACTOR=0.05
SAMPLE_GAP=10
NEED_CONSEC=3

usage() {
    sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'
}

while [ "$#" -gt 0 ]; do
    case "$1" in
    --events)
        events=${2:-}
        shift 2 || { usage >&2; exit 2; }
        ;;
    --events=*)
        events=${1#--events=}
        shift
        ;;
    --seed)
        seed=${2:-}
        shift 2 || { usage >&2; exit 2; }
        ;;
    --seed=*)
        seed=${1#--seed=}
        shift
        ;;
    --wait-max)
        wait_max=${2:-}
        shift 2 || { usage >&2; exit 2; }
        ;;
    --wait-max=*)
        wait_max=${1#--wait-max=}
        shift
        ;;
    --dry-run)
        dry_run=1
        shift
        ;;
    -h | --help)
        usage
        exit 0
        ;;
    *)
        echo "未知参数: $1" >&2
        usage >&2
        exit 2
        ;;
    esac
done

case "$events" in
'' | *[!0-9]*)
    echo "--events 必须为正整数: $events" >&2
    exit 2
    ;;
esac
case "$seed" in
'' | *[!0-9]*)
    echo "--seed 必须为非负整数: $seed" >&2
    exit 2
    ;;
esac
case "$wait_max" in
'' | *[!0-9]*)
    echo "--wait-max 必须为非负整数: $wait_max" >&2
    exit 2
    ;;
esac
[ "$events" -gt 0 ] || { echo "--events 必须为正整数: $events" >&2; exit 2; }

if [ ! -r /proc/pressure/cpu ] || [ ! -r /proc/pressure/io ]; then
    echo "读不到 /proc/pressure/cpu 或 /proc/pressure/io" >&2
    exit 2
fi

if [ "$dry_run" -eq 0 ] && [ ! -x ./build/huixin-perf-probe ]; then
    echo "缺少 ./build/huixin-perf-probe，先跑 ./scripts/build.sh" >&2
    exit 2
fi

nproc=$(nproc)
cpu_some=0.00
io_full=0.00
load1=0.00

# 取 /proc/pressure 里某一行（some/full）的 avg10 值。
read_avg10() {
    local file=$1 kind=$2
    awk -v kind="$kind" '$1 == kind {
        for (i = 2; i <= NF; i++) {
            if ($i ~ /^avg10=/) {
                sub(/^avg10=/, "", $i)
                print $i
                exit
            }
        }
    }' "$file"
}

sample_once() {
    cpu_some=$(read_avg10 /proc/pressure/cpu some)
    io_full=$(read_avg10 /proc/pressure/io full)
    load1=$(cut -d' ' -f1 /proc/loadavg)
    if [ -z "$cpu_some" ] || [ -z "$io_full" ] || [ -z "$load1" ]; then
        echo "采样失败: cpu_some='$cpu_some' io_full='$io_full' load1='$load1'" >&2
        exit 2
    fi
}

is_idle() {
    awk -v c="$cpu_some" -v i="$io_full" -v l="$load1" -v n="$nproc" \
        -v cl="$CPU_LIMIT" -v il="$IO_LIMIT" -v lf="$LOAD_FACTOR" \
        'BEGIN { exit !(c <= cl && i <= il && l <= lf * n) }'
}

window_line() {
    printf 'window=%s waited=%s cpu_some_avg10=%s io_full_avg10=%s load1=%s nproc=%s\n' \
        "$1" "$2" "$cpu_some" "$io_full" "$load1" "$nproc"
}

# 采样循环：连续 NEED_CONSEC 次全部为闲才算干净；超时按忙机处理。
start_ts=$SECONDS
consec=0
sample_no=0
while :; do
    sample_no=$((sample_no + 1))
    sample_once
    if is_idle; then
        consec=$((consec + 1))
    else
        consec=0
    fi
    waited=$((SECONDS - start_ts))
    echo "sample=$sample_no consec=$consec cpu_some_avg10=$cpu_some io_full_avg10=$io_full load1=$load1 nproc=$nproc waited=${waited}s" >&2
    if [ "$consec" -ge "$NEED_CONSEC" ]; then
        window=idle
        break
    fi
    if [ "$waited" -ge "$wait_max" ]; then
        window=busy
        break
    fi
    sleep "$SAMPLE_GAP"
done

if [ "$window" = busy ]; then
    window_line busy "$waited"
    if [ "$dry_run" -eq 0 ]; then
        mkdir -p "$(dirname "$baseline")"
        if [ ! -e "$baseline" ]; then
            printf '%s\n' \
                $'date\tcommit\tevents\tkeys\tnproc\tcpu_some_avg10\tio_full_avg10\tload1\trounds\tworst_p99_ms\tgate_ms\trounds_over\tgate\tverdict' \
                >>"$baseline"
        fi
        printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t-\t-\t-\t-\t-\tbusy\n' \
            "$(date '+%Y-%m-%dT%H:%M:%S%:z')" "$(git rev-parse --short HEAD)" \
            "$events" "-" "$nproc" "$cpu_some" "$io_full" "$load1" >>"$baseline"
    fi
    exit 3
fi

window_line idle "$waited"
if [ "$dry_run" -eq 1 ]; then
    exit 0
fi

# 语料：同参数同 sha256。生成器只读仓库 fixture。
gen_out=$(python3 scripts/gen_perf_log.py --events "$events" --seed "$seed" --out "$log_path")
echo "$gen_out"
keys=$(printf '%s\n' "$gen_out" | sed -n 's/.*keys=\([0-9]*\).*/\1/p')
[ -n "$keys" ] || { echo "生成器没给出 keys=" >&2; exit 2; }

probe_out=$(mktemp "${TMPDIR:-/tmp}/perf-probe.XXXXXX")
trap 'rm -f "$probe_out"' EXIT
set +e
./build/huixin-perf-probe --log "$log_path" --repeat 3 2>&1 | tee "$probe_out"
probe_status=${PIPESTATUS[0]}
set -e

rounds=$(grep -c '^round=' "$probe_out" || true)
worst=$(sed -n 's/^worst_p99=\([0-9][0-9.]*\)ms.*/\1/p' "$probe_out" | tail -1)
gate_ms=$(sed -n 's/.*gate_ms=\([0-9][0-9.]*\).*/\1/p' "$probe_out" | tail -1)
rounds_over=$(sed -n 's/.*rounds_over=\([0-9][0-9]*\).*/\1/p' "$probe_out" | tail -1)
gate=$(awk '/^worst_p99=/{for (i = 1; i <= NF; i++) if ($i ~ /^gate=/) { sub(/^gate=/, "", $i); print $i; exit }}' "$probe_out")

mkdir -p "$(dirname "$baseline")"
if [ ! -e "$baseline" ]; then
    printf '%s\n' \
        $'date\tcommit\tevents\tkeys\tnproc\tcpu_some_avg10\tio_full_avg10\tload1\trounds\tworst_p99_ms\tgate_ms\trounds_over\tgate\tverdict' \
        >>"$baseline"
fi

row_prefix=$(printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s' \
    "$(date '+%Y-%m-%dT%H:%M:%S%:z')" "$(git rev-parse --short HEAD)" \
    "$events" "$keys" "$nproc" "$cpu_some" "$io_full" "$load1")

if [ "$rounds" -eq 3 ] && [ -n "$worst" ] && [ "$probe_status" -le 1 ]; then
    printf '%s\t%s\t%s\t%s\t%s\t%s\tvalid\n' \
        "$row_prefix" "$rounds" "$worst" "$gate_ms" "$rounds_over" "$gate" >>"$baseline"
    exit 0
fi

# 窗口干净但探针没跑满三轮：数值列有多少填多少，verdict=incomplete，不算基线。
printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\tincomplete\n' \
    "$row_prefix" "$rounds" "${worst:--}" "${gate_ms:--}" "${rounds_over:--}" "${gate:--}" >>"$baseline"
echo "probe_status=$probe_status rounds=$rounds worst_p99=${worst:-}" >&2
exit 4
