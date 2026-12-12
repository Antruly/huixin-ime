# M9-f 验收记录

Refs #183。本单只做记录，不改源码、词库、测试与门槛。

记录环境：`origin/main = 7d31956`（`VERSION=0.2.50`），干净 detached worktree `/tmp/m9f-main`，
`./scripts/build.sh` 从零构建。语料只读，权重未重写。
另跑了一次 `./scripts/build.sh --deb`，产出 `build/huixin-ime_0.2.50_amd64.deb`。

## 1. 口径

- 语料：`~/.local/share/qingjian/records/input-log.jsonl`（只读，1028710 字节，mtime 2026-12-10 23:13）。
- 权重：主工作区 `build/m9-weights`，复跑前后 `learning/{weights,ngram}.tsv` mtime 均为
  `2026-12-11 09:59`，本轮未写。
- full：`--mode full`，`commits` 做分母。
- holdout：`--mode full --holdout 0.2`，前 80% 重建权重，`commits` 做分母。
- base：`--mode base`，只作对照，不进验收表。
- 名次分布：`--report` 的 TSV，只取 `events==1` 的行；负名次不计入分母。
- 构建：干净 worktree 里 `./scripts/build.sh`，取末 8 行并单独数 `warning:`。

## 2. 现状数据

| 档位 | commits | top1 | top3 | miss | miss_parse |
|---|---:|---:|---:|---:|---:|
| full | 2832 | 0.978 | 0.995 | 4 | 1 |
| full + holdout 0.2 | 558 | 0.884 | 0.943 | 3 | 2 |
| base（对照） | 2763 | 0.767 | 0.905 | 73 | 55 |

full 的名次分布（`events==1`）：`rank0 2770 + rank1 43 + rank2 5 = 2818`，
`2818 / 2832 = 0.99506`，刚好到 0.995 线。`rank>=3 14`、负名次 `4`，合计 `2836 = 2832 + 4`。

`2818` 这一档对应补词落位机制已在 `origin/main` 生效（`0daec39 feat(b74-r2)`，PR #483）；
若该机制不在 main 上，同口径会是 `2816/2832 = 0.994`。

下面 §3 的证据均来自本 worktree 自己 build 的二进制，未抄用主工作区旧产物。

## 3. 原始输出

### 3.1 构建

```text
$ ./scripts/build.sh
[ 96%] Linking CXX executable huixin-split-probe
[ 96%] Built target huixin-split-probe
[ 97%] Linking CXX executable huixin-selection-probe
[ 97%] Built target huixin-selection-probe
[ 98%] Linking CXX executable huixin-replay
[ 98%] Built target huixin-replay
[100%] Linking CXX executable huixin-settings
[100%] Built target huixin-settings
```

`warning:` 计数：2 条，均为 `src/config.cpp:141` / `:143` 的
`‘StandardPath’ is deprecated [-Wdeprecated-declarations]`，与本次改动无关。

### 3.2 full

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights \
    --report /tmp/m9f-full.tsv
commits=2832 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=4
events=2836 top1_all=0.977 top3_all=0.994 mrr_all=0.985
miss_parse=1 miss_dict=3 miss_truncated=0
```

### 3.3 full + holdout 0.2

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights \
    --holdout 0.2 --report /tmp/m9f-holdout.tsv
commits=558 top1=0.884 top3=0.943 mrr=0.918 avg_rank=0.701 miss=3
events=561 top1_all=0.879 top3_all=0.938 mrr_all=0.913
miss_parse=2 miss_dict=1 miss_truncated=0
```

### 3.4 base（对照）

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
commits=2763 top1=0.767 top3=0.905 mrr=0.846 avg_rank=0.860 miss=73
```

### 3.5 full 名次分布（`events==1`）

```text
$ awk -F'\t' 'NR==1{for(i=1;i<=NF;i++){if($i=="events")e=i; if($i=="full_rank")f=i}; next} $e==1{n++; r=$f+0; if(r<0)neg++; else if(r==0)c0++; else if(r==1)c1++; else if(r==2)c2++; else c3++} END{printf "rank0 %d rank1 %d rank2 %d rank>=3 %d <0 %d total %d\n",c0,c1,c2,c3,neg,n; printf "top3=%d\n",c0+c1+c2}' /tmp/m9f-full.tsv
rank0 2770 rank1 43 rank2 5 rank>=3 14 <0 4 total 2836
top3=2818
```

`top3 / commits = 2818 / 2832 = 0.99506`。

### 3.6 holdout 名次分布（`events==1`）

```text
$ awk -F'\t' 'NR==1{for(i=1;i<=NF;i++){if($i=="events")e=i; if($i=="full_rank")f=i}; next} $e==1{n++; r=$f+0; if(r<0)neg++; else if(r==0)c0++; else if(r==1)c1++; else if(r==2)c2++; else c3++} END{printf "rank0 %d rank1 %d rank2 %d rank>=3 %d <0 %d total %d\n",c0,c1,c2,c3,neg,n; printf "top3=%d\n",c0+c1+c2}' /tmp/m9f-holdout.tsv
rank0 493 rank1 25 rank2 8 rank>=3 32 <0 3 total 561
top3=526
```

### 3.7 纠错探针

```text
$ ./build/huixin-probe --cases tests/correction/cases.tsv
total=34 pass=34 fail=0
```

### 3.8 会话探针

```text
$ ./build/huixin-session-probe --cases tests/session/cases.tsv
total=35 pass=35 fail=0
```

### 3.9 性能探针

```text
$ uptime
 10:26:17 up 5 days, 14:27,  1 user,  load average: 4.43, 5.05, 4.47

$ ps -eo pid,pcpu,comm --sort=-pcpu | head -8
    PID %CPU COMMAND
  29028 91.7 qemu-system-x86
  14229 13.8 windows
  11804  7.5 hermes
  12039  7.4 chrome
   6445  5.5 gnome-shell
   6791  5.2 localsearch-3
2146067  5.1 chrome

$ ./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
round=1/3 p50=0.47ms p95=5.19ms p99=6.74ms first_p50=1 first_p95=1 none=0
round=2/3 p50=0.49ms p95=5.23ms p99=6.80ms first_p50=1 first_p95=1 none=0
round=3/3 p50=0.48ms p95=4.88ms p99=7.11ms first_p50=1 first_p95=1 none=0
keys=342 samples=342 p50=0.48ms p95=5.19ms p99=6.80ms first_p50=1 first_p95=1 none=0 commits=54
worst_p99=7.11ms worst_round=3/3 worst_first_p95=1 gate_ms=8.00 rounds_over=0 gate=1
```

## 4. 验收表逐项核对

| 指标 | 要求 | 实测 | 判定 |
|---|---|---|---|
| full `miss` | ≤ 14 | 4（§3.2） | 通过 |
| full `miss_parse` | ≤ 5 | 1（§3.2） | 通过 |
| full `top1` | ≥ 0.967 | 0.978（§3.2） | 通过 |
| full `top3` | ≥ 0.995 | 0.995 / 2818 条（§3.5） | 通过（贴线） |
| holdout `top1` | ≥ 0.881 | 0.884（§3.3） | 通过 |
| session-probe | 15/15 | 35/35（§3.8） | 通过（现有用例已扩到 35 条） |
| p99 | ≤ 8 ms | worst_p99=7.11ms，rounds_over=0（§3.9） | 通过 |

判定与 §3 的行一一对应：`miss`/`miss_parse`/`top1`/`top3` 取 §3.2，holdout 取 §3.3，
session 取 §3.8，p99 取 §3.9 的 `worst_p99`。`miss_dict` 不在验收表内，full 为 3，
相对基线未变差。

## 5. 未达标项与残余缺口

本轮七项全部测到，且均达到 `#183` 验收表要求，没有「未达标」项，也没有「本轮没测」项。

两点边界情况如实记下，不构成未达标：

- full `top3` 为 `2818/2832 = 0.99506`，刚好压线；少 1 条就会掉到 0.9947 印成 0.994。
  验收按「≥ 0.995」判通过，但余量为 0 条。
- 性能探针运行时机器有负载（load average 4.43，`qemu-system-x86` 占 91.7% CPU），
  `worst_p99=7.11ms` 仍在 8ms 门槛内且 `rounds_over=0`，无需按负载豁免处理。

`miss_dict=3`（full）属词库缺口，不在本单范围，未做进一步分析。
