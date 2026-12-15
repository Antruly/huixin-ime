# 性能基线口径

`perf/baseline.tsv` 记录的是「空闲窗口里跑出来的 p99」。这不是一条随时都能测到的数，
所以本文件说明：什么算干净窗口、阈值怎么定、忙机读数为什么作废、怎么复现一条基线。

## 1. 一条基线包含什么

| 列 | 含义 |
|---|---|
| `date` | 采样时刻，本机时区 |
| `commit` | `git rev-parse --short HEAD` |
| `events` | 语料事件数，由 `scripts/gen_perf_log.py --events` 决定 |
| `keys` | 语料里 commit 事件的键数，由生成器末行给出 |
| `nproc` | 采样时 `nproc` |
| `cpu_some_avg10` | `/proc/pressure/cpu` 的 `some avg10` |
| `io_full_avg10` | `/proc/pressure/io` 的 `full avg10` |
| `load1` | `/proc/loadavg` 第一列 |
| `rounds` | 实际跑完的轮数 |
| `worst_p99_ms` | 各轮 p99 的最大值，取自探针 `worst_p99=` 行 |
| `gate_ms` | 判定线，来自探针 `gate_ms=`，本仓库是 `8.00` |
| `rounds_over` | 超判定线的轮数 |
| `gate` | 探针判定 `1` 通过 / `0` 未通过 |
| `verdict` | `valid` / `busy` / `incomplete` |

## 2. 什么算干净窗口

`scripts/perf-baseline.sh` 每 10 秒采一次，连续 3 次同时满足才算干净：

- `cpu_some_avg10 ≤ 5.00`，即 CPU 上至少有一个任务被拖住的时间占比不超过 5%；
- `io_full_avg10 ≤ 5.00`，即所有任务都因 IO 停等的时间占比不超过 5%；
- `loadavg1 ≤ 0.05 × nproc`，28 核机器即 1.40。

三条要同时成立，缺一条就重新数三次。

## 3. 阈值怎么定

- 只看 `loadavg` 会误判：2026-12-15 16:03 的采样里 `nproc=28`、`cpu some avg10=0.00`、
  `io full avg10=19.61`、`loadavg1=1.98`。CPU 完全闲、load 看着不高，但 IO 已经堵住，
  这时测出来的 p99 是排队时间，不是解码时间。
- `/proc/pressure` 的 `avg10` 是 10 秒滑窗，和 10 秒采样间隔对得上，一个采样立刻反映变化。
- 5% 和 `0.05 × nproc` 是留够余量的上限：正常输入法解码是 CPU 密集的毫秒级操作，
  背景负担在这个量级以下时，同一 commit 的两次 `worst_p99` 落在 0.5 ms 以内（见
  `docs/verification/b87.md`）。超过这条线，读数随背景负载漂移，不能再当基线。

## 4. 忙机读数为什么作废

同一 commit 在不同负载下 p99 能差 0.3 ms 以上，b130 的判定线三轮都被这件事顶穿
（#746 / #752 / #757），#759 在空闲机测出 `main` 自己就是 `worst_p99=8.80 / 8.97 ms`。
如果拿忙机读数当基线，下一次改动会被迫和一条本来就虚高的数比，判定线失去意义。
所以：窗口不干净时不跑探针，只写一行 `verdict=busy`（数值列填 `-`），退 3。

## 5. 语料

- 生成器：`scripts/gen_perf_log.py`，只读仓库 fixture：
  `tests/replay/sample.jsonl`、`tests/replay/full.jsonl`、`tests/session/cases.tsv`。
- 随机源只有固定 seed 的伪随机数；不读真实输入日志、不联网、不取当前时间。
- 同一 `--events` / `--seed` 两次运行，`sha256` 必须相同；末行 `events= keys= sha256= seed=`
  就是语料的指纹，基线行里记 `events` / `keys`，复现时对一下 sha256 即可。
- 语料写 `build/perf-log.jsonl`，不入库。

## 6. 怎么复现一条基线

```bash
./scripts/build.sh                                   # 先出 build/huixin-perf-probe
scripts/perf-baseline.sh --dry-run                   # 只看窗口判定，不跑探针
scripts/perf-baseline.sh                             # 等干净窗口，跑三轮，追加一行
tail -1 perf/baseline.tsv
```

- `--events` 默认 200000；单轮超过 12 分钟就把事件数降到实际跑得完的最大值，
  用同一个 `--events` 重跑，并把实际值写进验收文档。
- `--seed` 默认 20261215；`--wait-max` 默认 1800 秒，等不到干净窗口就写 `verdict=busy` 退 3。
- 探针原样跑 `./build/huixin-perf-probe --log build/perf-log.jsonl --repeat 3`，
  `--gate-ms` 不传，判定线保持 8.00。
- `scripts/measure.sh` 的 perf 段保持原样，仍是一次即止的记录项；本基线是它的参照系，
  不替代它。
