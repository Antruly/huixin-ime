# 任务：四～六键简拼生成成本收口，p99 ≤ 8.00 ms（b130，closes: no，Refs #53）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

M9 硬指标里只剩 `p99 ≤ 8.00 ms` 没过，是本阶段最后一条自动项。b128（#736）与 b129 两轮都只守住
「改动版不比未改动版差 0.1 ms」的口径，长尾本身没查；#467 与 #731 的审查评论都把
「8.00 ms 绝对线在改动前就不过，需单查长尾来源」留成待办。本单只做延迟，不改排序口径。

## 已核实事实

审查在本机 `/tmp` detached worktree（`origin/main = 1ec2838`，`VERSION=0.3.35`）自建 Release 构建、
默认数据根（`XDG_DATA_HOME` 未设置）、`host load 2.2–3.5`（28 核）实测：

```text
round=1/3 p50=1.03ms p95=5.99ms p99=9.33ms first_p50=1 first_p95=1 none=0
round=2/3 p50=1.07ms p95=6.19ms p99=9.92ms first_p50=1 first_p95=1 none=0
round=3/3 p50=1.03ms p95=6.02ms p99=9.49ms first_p50=1 first_p95=1 none=0
keys=11014 samples=11014 p50=1.03ms p95=6.02ms p99=9.49ms first_p50=1 first_p95=1 none=0 commits=2941
worst_p99=9.92ms worst_round=2/3 worst_first_p95=1 gate_ms=8.00 rounds_over=3 gate=0
```

同一份样本按键入长度分桶（`over8` = 该桶里 >8.00 ms 的样本数）：

```text
bucket len=1 n=2941 p50=1.09 p95=1.94 p99=2.15 over8=0
bucket len=2 n=2890 p50=0.43 p95=2.76 p99=3.31 over8=0
bucket len=3 n=2057 p50=0.36 p95=2.48 p99=3.08 over8=0
bucket len=4 n=1422 p50=3.64 p95=7.66 p99=12.68 over8=63
bucket len=5 n=848 p50=2.44 p95=8.35 p99=12.88 over8=56
bucket len=6 n=463 p50=1.48 p95=9.38 p99=11.82 over8=40
bucket len=7 n=235 p50=1.25 p95=8.72 p99=12.35 over8=15
bucket len=8 n=88 p50=1.08 p95=12.08 p99=13.42 over8=16
bucket len=9+ n=70 p50=1.55 p95=13.70 p99=14.86 over8=19
```

- 合计 `over8 = 209 / 11014 = 1.9%`，p99 正好落在这一堆里；1–3 键一条都没超。
- 最慢 25 条样本全是纯首字母串：`smsm 19.28 / zmyl 19.28 / bjyy 18.04 / zbhlm 16.14 / zbhl 15.39 /
  gxqm 15.27 / jiaosm 15.88 / haolm 13.96 / gognqingtuan 13.99`，没有一条是带元音的全拼串，
  所以长尾不是随机噪声，集中在 4 键以上的缩写串生成路径。
- `src/core/pinyin_core.cpp:3027-3033` 是缩写串命中 `abbrevIndex_` 的入口，`:1957` 起是 `wideDecoded()`；
  两者的成本占比尚未测过，本单第一步就是把占比测出来再动手。

## 要做

1. **先给探针加归因输出**。`tools/perf_probe.cpp` 增加 `--slow-top N`（默认 0 = 不打印），在汇总行之后按固定格式输出两段：

   ```text
   bucket len=<L> n=<n> p50=<x> p95=<x> p99=<x> over8=<n>     # L 取 1..8 与 9+，over8 为该桶 >8.00 ms 的样本数
   slow <键入前缀> <ms>ms                                      # 按从慢到快，打印前 N 条
   ```

   现有默认输出（`round=`、`keys=`、`worst_p99=` 三种行）逐字节不变；`--help` 补上新开关；退出码语义不变。
2. **压掉 4–6 键缩写串的单键成本**。判定线：同一份日志、同一数据根、`--repeat 3`，
   `worst_p99 ≤ 8.00 ms`；`p95` 不得高于未改动版 `6.19 ms + 0.3 ms`；
   `bucket len=4/5/6` 三桶的 `over8` 必须都降到 0（这三桶合计 159 条，占全部 `over8` 的 76%）。
   允许的做法（判据只看数字）：同一 `keys` 的缩写解只解一次并缓存；复用 `scratch_` 与
   `wideDecoded()` 现有的按串缓存；把「每个候选一次 `clear()/type()`」的循环换成一次解码拿整表；
   复用临时容器（`unordered_set`、`std::string`）而不是每次新建。
3. **行为必须逐字节不变**。改动前后对下列 24 条键逐条跑 `--keys`，输出必须逐行相同
   （行序、名次、`correction` / `rule` / `source` 三列全同）：
   `zbhl zbhlm zmyl smsm bjyy gxqm haolm zbhaolm jiaosm gognqingtuan gognqingtua gongzhognhao
   gongzhognh yidon weilianj duoguimk buxianshib shijianjingg shijianjing siyi wdhx wdhxl bdin wdin`。
   任一条不同即算改口径，直接判退；「少给候选换延迟」不算完成。

## 不许

- 不调 `kMaxCandidates` / `kPerMissingKeyCandidate` / `kMaxMissingKeyTargets` / `kMinMissingKeyKeys`
  这类名额常数，不删候选、不加抑制、不动学习权重、不改 `data/`。
- 不改 `tools/` 下除 `perf_probe.cpp` 以外的文件；不改 `scripts/`、`data/`、`assets/`、`.cc/`。
- 不改判定线（`--gate-ms` 默认仍是 8.00），不把 p99 写成「环境长尾」了事：未改动版与本单的数字必须并排给。
- 不自己另建 `main` worktree，未改动版数字用本单「已核实事实」里的 `origin/main 1ec2838` 实测。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`；
  不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<user>/` 绝对路径（用 `~/`）。

## 交付物

- `tools/perf_probe.cpp` 的 `--slow-top` 与分桶输出；`src/core/pinyin_core.cpp`（必要时 `src/core/correction.*` 的只读辅助）的成本改法；`VERSION` 第三位 +1（开工时现读）。
- `docs/verification/b130.md`：`## 1. 口径` / `## 2. 改动` / `## 3. 原始输出` / `## 4. 结论` / `## 5. 遗留`。
  - §3 必贴：`--repeat 3 --slow-top 25` 本单的完整输出（三轮 `round=` 行、`keys=` 行、`worst_p99=` 行、`bucket` 段、`slow` 段）；
    24 条 `--keys` 改动前后 `diff` 的命令与退出码（无输出即相同，也要贴）；
    `--mode full --weights-dir build/m9-weights` 与加 `--holdout 0.2` 两次回放的汇总行；
    `--report-diff <改动前.tsv> <本单.tsv>` 的汇总；`./scripts/build.sh` 末尾 8 行；
    `./scripts/build.sh --deb` 出包行；`scripts/check-deb.sh` 汇总；测前与测后各一次 `uptime`。
  - §4 逐条核对，p99/p95 给「未改动 `1ec2838` / 本单」两列数字与差值；`bucket len=4/5/6` 的 `over8` 三桶都要给。
  - §5 只写确实没做完的；若仍有超线样本，列出串与毫秒。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 22 轮，构建最多 4 次。第 3 次 Bash 之前先写出 `docs/verification/b130.md` 骨架；
第 6 次 Bash 之前 `--slow-top` 必须已落地并跑出第一份分桶表，拿到数据再改引擎。
