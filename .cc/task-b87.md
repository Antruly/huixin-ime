# 任务：性能干净基准——空闲窗口 3 轮 × 20 万事件，落 `perf/baseline.tsv`（b87，Closes #782）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b130 的 p99 判定线连烧三轮（#746 / #752 / #757），第三轮在空闲机测出 `main` 自己
`worst_p99=8.80 / 8.97 ms`（issue #759）；#451、#467 之后也卡在同一条线上。

卡住的不只是判定线，还有取数口径：所有 perf 读数都是「跑一次」的瞬时值，跑之前不判机器忙不忙，
同一 commit 两次能差 0.3 ms 以上。本单按 `docs/ROADMAP.md` M11 的 b87 条目建一条可复现的干净基线：
固定语料 + 判窗口 + 每行带主机条件。只建基线，不改判定线，不动引擎。

## 已核实事实

- `perf/` 目录不存在；需求原文在 `docs/ROADMAP.md` M11 表「性能干净基准（空闲机 3 轮 × 20 万事件，
  落 `perf/baseline.tsv`）｜数字可复现，忙机数据作废」。
- `scripts/measure.sh:197-199` 就是一次即止：
  `run_step perf "perf：--repeat 3（gate=0 只记录，不算失败）" 1 ./build/huixin-perf-probe --log "$log_path" --repeat 3`；
  `:157-161` 里 `gate=0` 只记录不判失败。
- `scripts/measure.sh:175-176` 只在开跑前 `cat /proc/pressure/cpu /proc/pressure/io` 一次，跑完不再采样，
  没有 load/pressure 门控。
- `tools/perf_probe.cpp:3-5` 参数：`--repeat N`、`--limit N`、`--gate-ms MS`（默认 8.00）。
- `tools/perf_probe.cpp:405-418` 每轮打 `round=i/N p50=.. p95=.. p99=..`；`:424-449` 汇总打
  `keys=.. samples=.. p50=.. p95=.. p99=..` 与
  `worst_p99=..ms worst_round=i/N worst_first_p95=.. gate_ms=8.00 rounds_over=.. gate=..`；
  `worst_p99` 是各轮 p99 的最大值，超线进程退 1。
- 语料 fixture：`tests/replay/sample.jsonl` 62 行、`tests/replay/full.jsonl` 30 行，字段
  `t/event/id/app/keys/pinyin/text/index/top/source/corrected/ms/cap`；
  `tests/session/cases.tsv` 367 行可作键串来源。
- 现网日志只有 2941 commit / 11014 键（#759），本机 `~/.local/share/qingjian/records/input-log.jsonl`
  1028831 字节 —— 本单**不读**它，语料只从仓库 fixture 确定性扩增。
- 2026-12-15 16:03 采样：`nproc=28`、`/proc/pressure/cpu` some `avg10=0.00`、
  `/proc/pressure/io` full `avg10=19.61`、`loadavg1=1.98`。cpu 闲、io 满，只看 load 会误判「空闲」。

## 要做

1. `scripts/gen_perf_log.py`：`--events 200000 --seed 20261215`，从上面三个 fixture 确定性扩增，
   写 `build/perf-log.jsonl`（不入库），末行打 `events= keys= sha256= seed=`。
   同一参数两次 `sha256` 必须相同；不得用当前时间、随机源以外的非确定性输入，不读真实日志、不联网。
2. `scripts/perf-baseline.sh`：
   - 窗口判定：连续 3 次采样（间隔 10 s）同时满足 `cpu_some_avg10 ≤ 5.00`、`io_full_avg10 ≤ 5.00`、
     `loadavg1 ≤ 0.05 × nproc`；`--wait-max` 默认 1800 s，超时打
     `window=busy waited=<s> cpu_some_avg10=.. io_full_avg10=.. load1=.. nproc=..` 退 3，**不跑探针**；
   - 干净时先打 `window=idle waited=<s> ...`，再原样跑
     `./build/huixin-perf-probe --log build/perf-log.jsonl --repeat 3`，探针输出逐行透传；
   - 往 `perf/baseline.tsv` 追加一行，列固定、以 Tab 分隔（表头一行）：
     `date` / `commit` / `events` / `keys` / `nproc` / `cpu_some_avg10` / `io_full_avg10` / `load1` /
     `rounds` / `worst_p99_ms` / `gate_ms` / `rounds_over` / `gate` / `verdict`；
   - `verdict=valid` 只在窗口干净且三轮都跑完时写；忙机 / 超时写 `verdict=busy`，`worst_p99_ms` 与
     `rounds` 等数值列填 `-`；
   - `--dry-run` 只打窗口判定、不跑探针；`--events` / `--seed` / `--wait-max` 透传给生成器与判定。
3. `perf/baseline.tsv` 入库：表头 + 本轮一条 `verdict=valid` 行，`commit` 取 `git rev-parse --short HEAD`。
4. `docs/PERF.md`：口径（什么算干净窗口、阈值怎么定、忙机行为什么作废、怎么复现一条基线）。
5. `docs/verification/b87.md`：按下面交付物里的四类原始输出写满。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`CMakeLists.txt`、`scripts/measure.sh`（perf 段保持原样），不改判定线 8.00 ms。
- 不读 `~/.local/share/qingjian` 下的真实输入日志，不把用户输入数据写进仓库。
- 不联网、不装包；不启停 fcitx5，不碰 `~/.config/fcitx5`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `scripts/gen_perf_log.py`、`scripts/perf-baseline.sh`（可执行）、`perf/baseline.tsv`、`docs/PERF.md`。
- `docs/verification/b87.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 同一参数跑两次生成器的 `events= keys= sha256= seed=` 两行；
  - 一次 `--dry-run` 的窗口判定行与 `exit=`；
  - 一次干净窗口的完整 perf 原始输出（三轮 `round=` 加 `worst_p99=` 行）与随后的 `cat perf/baseline.tsv`；
  - 一次忙机路径：`--wait-max 0` 的输出与 `exit=`，并 `tail -2 perf/baseline.tsv` 证明只多了 `verdict=busy` 行；
  - `./scripts/build.sh` 末尾 8 行；
  - `./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 的末行（证明打包没被脚本改动带坏）。
- `## 4. 结论` 逐条核对：同一 commit 两次 `worst_p99` 相差 ≤ 0.50 ms（贴两次数）、语料 `sha256` 一致、
  忙机不产 `valid` 行、判定线仍是 8.00 ms。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 2 次。第 10 分钟前先建 `docs/verification/b87.md` 骨架（节标题与口径写满）；
第 30 轮前 `gen_perf_log.py` 必须能出 20 万事件且两次 `sha256` 相同。
20 万事件单轮 perf 超过 12 分钟就把 `--events` 降到实际能跑完的最大值，把实际值写进文档，
不许只写「跑不动」。
