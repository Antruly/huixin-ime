# 任务：四～六键简拼生成成本收口（第二轮，closes: no，Refs #53）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

同一条需求已经判退一轮（PR #746，`4fe7cfa`），本单是第二轮，判据不变，只补上次没做的那一半。

PR #746 的问题不是「效果差一点」，是**引擎零改动**：`git diff <merge-base>..4fe7cfa -- src/` 为空，
三个文件里只有 `VERSION`（0.3.35→0.36）、`docs/verification/b130.md`、`tools/perf_probe.cpp`（+81/-6）。
也就是说只完成了「先加归因输出」，`## 要做` 第 2 条（压 4–6 键缩写串的单键成本）与
`## 交付物` 里的 `src/core/pinyin_core.cpp` 一项都没落地，门槛数字一个没动：
`worst_p99=9.31ms rounds_over=3 gate=0`、退出码 1。

**本单只有一件事算交付：`src/core/pinyin_core.cpp` 里 4–6 键缩写串的每键成本降下来，
`worst_p99 ≤ 8.00 ms` 且 `bucket len=4/5/6` 三桶 `over8=0`。** 探针归因只是手段，不是交付物。

## 已核实事实

审查在 `origin/main = 7d20ec5`（`VERSION = 0.3.35`）的 detached worktree、默认数据根
（`XDG_DATA_HOME` **未设置**）、自建 Release 构建、`--repeat 3 --slow-top 25` 实测。
日志 `~/.local/share/qingjian/records/input-log.jsonl`（1028831 字节，2941 条 commit / 11014 键）。
`4fe7cfa` 相对 `origin/main` 只多了 `tools/perf_probe.cpp` 的开关，**引擎与基线逐字节相同**，
所以下面这份就是基线：

```text
round=1/3 p50=1.01ms p95=5.87ms p99=9.28ms first_p50=1 first_p95=1 none=0
round=2/3 p50=1.01ms p95=5.89ms p99=9.15ms first_p50=1 first_p95=1 none=0
round=3/3 p50=1.10ms p95=6.27ms p99=9.99ms first_p50=1 first_p95=1 none=0
keys=11014 samples=11014 p50=1.01ms p95=5.89ms p99=9.28ms first_p50=1 first_p95=1 none=0 commits=2941
worst_p99=9.99ms worst_round=3/3 worst_first_p95=1 gate_ms=8.00 rounds_over=3 gate=0
bucket len=1 n=2941 p50=1.16 p95=2.13 p99=2.38 over8=0
bucket len=2 n=2890 p50=0.46 p95=2.94 p99=3.56 over8=0
bucket len=3 n=2057 p50=0.36 p95=2.59 p99=3.26 over8=0
bucket len=4 n=1422 p50=3.72 p95=8.08 p99=12.97 over8=73
bucket len=5 n=848 p50=2.49 p95=8.60 p99=13.28 over8=66
bucket len=6 n=463 p50=1.53 p95=9.72 p99=12.42 over8=43
bucket len=7 n=235 p50=1.28 p95=9.08 p99=12.49 over8=18
bucket len=8 n=88 p50=1.10 p95=12.26 p99=13.91 over8=15
bucket len=9+ n=70 p50=1.55 p95=14.19 p99=15.14 over8=20
slow zbhlm 20.94ms / zmyl 20.75ms / smsm 20.64ms / zbhl 19.70ms / bjyy 19.57ms /
     zbhlm 18.33ms / zmyl 17.04ms / zbhaolm 16.37ms / gxqm 16.12ms / jiaosm 15.88ms
```

（测前 load 5.42、测后 4.97，28 核；PR #746 在 load 1.90 下同一探针给 `len=4/5/6 over8=58/49/38`，
`worst_p99=9.31`。**同一份代码、同一份日志，`over8` 随机器负载在 145–182 之间摆，p99 在 9.1–10.0 之间摆，
说明离 8.00 不是差一点点，是要真降成本。**）

关键读数：

- `over8` 合计 235 / 11014 ≈ 2.1%。p99 取的是第 110 慢的样本，所以要让 `worst_p99 ≤ 8.00`，
  `>8ms` 的样本总数必须压到 **110 条以内**。
- 4/5/6 三桶 `over8 = 73+66+43 = 182`，占全部 `over8` 的 77%；把这三桶压到 0 之后，
  7/8/9+ 三桶合计 53 条 < 110，p99 自然进线。这就是判定线只盯 4/5/6 的原因。
- **3 键到 4 键之间有台阶**：`p50` 从 0.36 ms 跳到 3.72 ms（10 倍），而 4 键桶的 `p50` 本身就
  超过 1–3 键桶的 `p99`。所以长尾不是几条离群样本，是「4 键起整条路径换了一条」。
  先定位这个台阶的触发条件（哪个分支在 4 键起开始出候选、之后每键又重算哪一段），
  再决定缓存什么；只优化最慢那 25 条样本不会有任何用处。
- 最慢样本全是纯首字母串（`zbhlm zmyl smsm zbhl bjyy zbhaolm gxqm jiaosm gognqingtuan`），
  没有一条带元音的全拼串：长尾集中在缩写串生成路径，不在拼写解码本身。
- 代码位置（`origin/main`，改动前先 `git grep -n` 复核行号）：`abbrevIndex_` 命中入口
  `src/core/pinyin_core.cpp:3027-3033`，同形另一处 `:3630-3636`；`wideDecoded()` 在 `:1957`；
  `decodeCacheEntry()` 在 `:1946`（按串缓存，`DecodeCache`）；`hasSystemAbbrev()` 的几处判断在
  `:2554 :2595 :2685 :2699 :3131 :3381`。
- 探针现状：`tools/perf_probe.cpp` 在 `origin/main` 上是 451 行，**没有** `--slow-top`（PR #746 已关，
  那 81 行没进 main）。本单要自己重新加上，详见第 1 条。

## 要做

按这个顺序做，前一条没验过不进下一条：

1. **给探针加归因输出**（`tools/perf_probe.cpp`，只此一个 `tools/` 文件）：
   - `--slow-top N`（默认 0 = 不打印），汇总行之后输出 `bucket len=<L> n=<n> p50=<x> p95=<x> p99=<x> over8=<n>`
     九行（L 取 1..8 与 `9+`）与 `slow <键入前缀> <ms>ms` 前 N 条；`--help` 补开关。
   - 现有默认输出（`round=`、`keys=`、`worst_p99=` 三类行）逐字节不变，退出码语义不变。
   - 这一步只是工具，验完立刻进第 2 条，不许在探针上打磨。
2. **定位 4 键台阶**：用第 1 条的输出加上你自己的计数（可以临时在本地加打印，**但不许提交**
   除了 `--slow-top` 之外的调试输出），说清 4–6 键缩写串一次按键到底做了什么、各段耗时占比多少。
   把占比写进验收文档 §2。
3. **按占比改 `src/core/pinyin_core.cpp` 的成本**：判定线只看数字——
   `worst_p99 ≤ 8.00 ms`，`bucket len=4/5/6` 三桶 `over8` 全为 0，`p95` 不高于同批基线 +0.3 ms。
   允许的做法：同一 `keys` 的缩写解只解一次并缓存；复用 `scratch_` 与 `wideDecoded()` 现有按串缓存
   （`decodeCacheEntry()`）；把「每个候选一次 `clear()/type()`」的循环换成一次解码拿整表；
   复用临时容器而不是每次新建；把每键都重算的整表提到键序列不变时只算一次。
   **不许靠删候选或加抑制换延迟。**
4. **行为必须逐字节不变**：改动前后对下列 24 条键逐条跑 `--keys`，输出逐行相同
   （行序、名次、`correction` / `rule` / `source` 三列全同）：
   `zbhl zbhlm zmyl smsm bjyy gxqm haolm zbhaolm jiaosm gognqingtuan gognqingtua gongzhognhao
   gongzhognh yidon weilianj duoguimk buxianshib shijianjingg shijianjing siyi wdhx wdhxl bdin wdin`。
   任一条不同即算改口径，直接判退。

## 不许

- 不改判定线：`--gate-ms` 默认仍是 8.00，`over8` 的阈值仍是 8.00；不把 p99 写成「环境长尾」了事。
  未改动版与本单的数字必须并排给，且**同一次会话里背靠背各跑一次**（`uptime` 前后各记一行）。
- 不调 `kMaxCandidates` / `kPerMissingKeyCandidate` / `kMaxMissingKeyTargets` / `kMinMissingKeyKeys`
  这类名额常数，不删候选、不加抑制、不动学习权重、不改 `data/`。
- 不改 `tools/` 下除 `perf_probe.cpp` 以外的文件；不改 `scripts/`、`data/`、`assets/`、`.cc/`。
- 不许拿「加了探针 + 文档写清还没达标」结案（PR #746 就是这一条）：`git diff --stat origin/main -- src/`
  为空即整轮判废，`over8` 不为 0 也整轮判废。
- 不自己另建 `main` worktree，不自称真机验收；验收只用 `./build/*-probe` 与 `./build/huixin-replay`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`；
  不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<user>/` 绝对路径（用 `~/`）。

## 交付物

- `tools/perf_probe.cpp` 的 `--slow-top`；`src/core/pinyin_core.cpp` 的成本改法（必要时只读辅助）；
  `VERSION` 第三位 +1（开工时 `cat VERSION` 现读，别抄本文档的数字）。
- `docs/verification/b130-r2.md`，五节 `## 1. 口径` / `## 2. 改动` / `## 3. 原始输出` / `## 4. 结论` /
  `## 5. 遗留`：
  - §2 写清 4 键台阶的触发条件、各段成本占比（改前改后各一次）、缓存键是什么；
  - §3 贴**改前与改后**两次 `huixin-perf-probe --repeat 3 --slow-top 25` 的完整原始输出
    （含九行 bucket 与 slow 段）、24 条 `--keys` 的 `diff` 退出码与行数、`build.sh` 末尾 8 行、
    `--deb` 出包行、`check-deb.sh` 汇总、两次 `uptime`；数据根口径写死（`--weights-dir` 用了哪个
    就写哪个，别再出现「任务里写的目录不存在所以换了一份」而不写明差异）；
  - §4 逐条核对：① `worst_p99 ≤ 8.00`；② `len=4/5/6 over8 = 0`；③ `p95 ≤ 基线+0.3`；
    ④ 24 条 `diff` 全空；⑤ `VERSION` 只动第三位；
  - §5 只写确实没做完的；**不许留「（待填）」**，`scripts/check-delivery.sh` 会挡。
- 收尾自检原始输出（进 §3）：`git diff --stat origin/main -- src/`（必须非空）、
  `grep -c 待填 docs/verification/b130-r2.md`（必须 0）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 22 轮，构建最多 3 次。

- **第 1 次 Bash 之前（动手读代码前）**：先落地 `docs/verification/b130-r2.md` 的五节骨架（`## 1. 口径` …
  `## 5. 遗留`，每节先写「本节要放什么」），`scripts/check-delivery.sh` 只认本轮 `docs/verification/`
  有改动，缺文档整轮判废、代码随工作区丢。上一轮 PR #746 就是代码与文档错序。
- 第 3 次 Bash 之前：只读 `tools/perf_probe.cpp` 与 `src/core/pinyin_core.cpp` 的
  `:2900-3100`、`:3550-3700`、`:1900-2050` 三段，不翻其他文件。
- 第 6 次 Bash 之前：`--slow-top 25` 已能打出九行 bucket（探针改完就跑一次，别打磨格式）。
- 第 10 次 Bash 之前：4 键台阶的触发条件已经写下来（一句话能说清哪个分支、哪段成本）。
- 第 16 次 Bash 之前：`len=4/5/6 over8` 至少有一桶到 0；三桶都没动就停下，把占比与卡点写进 §5，
  不要硬撑到预算耗尽。
- 结束前：`worst_p99 ≤ 8.00` 与 `over8` 数字出来，24 条 `diff` 全空，`src/` 有改动。
