# 任务：四～六键简拼冷启动首解成本收口（第四轮，closes: no，Refs #53）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

同一条需求判退三轮：PR #746（引擎零改动）、PR #752（热路径降下来了，冷启动轮没进线）、
PR #757（`7099beb`：加的是「同一个串第二次解码」的进程级缓存，冷启动轮每个串只解一次、
缓存根本不命中，所以 `worst_p99` 8.28–9.27 仍然 `gate=0`）。

`7099beb` 不是白做：`rounds_over` 从 3 降到 1、`worst_p99` 少约 0.9 ms、24 条 `--keys` 逐字节相同、
`session 38/38`、`deb/check-deb` 36/36、`--report-diff moved=0`，这些审查都复核过。
本单**只做一件事**：把**首解**成本降下来，让 `--repeat 3` 的 `worst_p99 ≤ 8.00`。

## 已核实事实

- 口径：`origin/main = 9307f32`，`VERSION = 0.3.36`，日志
  `~/.local/share/qingjian/records/input-log.jsonl`（1028831 字节 / 2941 commit / 11014 键），
  默认数据根（**不设** `XDG_DATA_HOME`）。
- 起点代码是分支 `task/task-b130-r3-1215104624` 的 `7099beb`。开工先把这两个文件落到工作区：

  ```bash
  git show 7099beb:src/core/pinyin_core.cpp > src/core/pinyin_core.cpp
  git show 7099beb:tools/perf_probe.cpp   > tools/perf_probe.cpp
  ```

  `7099beb` 的 `tools/perf_probe.cpp` 只加了 `--slow-top N` 的分桶与慢样本输出，
  `--gate-ms` 判据、`p99` 算法、`--repeat` 语义与 `origin/main` 逐字节相同，可以照用。
  只取这两个文件，`VERSION` 等别的不要从那个分支带。
- 审查实测（11:38–11:42，`load 5.30 / 3.39 / 2.81`，base = `origin/main` 的 `src/`，PR = `7099beb`，
  三对交错跑）：

  ```text
  base  worst_p99=9.63 / 9.35 / 9.14   rounds_over=3   gate=0
  PR    worst_p99=8.28 / 9.27 / 8.40   rounds_over=1   gate=0
  ```

  九次跑全部 `gate_ms=8.00 gate=0`。
- 冷启动轮分桶（`7099beb`、`--repeat 1`）：`len=4 over8=35`、`len=5 over8=28`、`len=6 over8=28`、
  `len=7 over8=14`、`len=8 over8=15`、`len=9+ over8=18`，合计 **138** 条。
  `p99` 取第 110 慢样本，所以 `over8` 合计必须 ≤ 110 才可能进线，现在差 28 条。
- 慢串（`--slow-top 25`，与基线是同一批）：`smsm / bjyy / zmyl / zbhlm / jiaosm / gxqm / zuiyouj /
  zbhl / zbhaolm / gognqingtuan / gognqingtua / gongzhognhao`。这十二个串首解都在 13 ms 以上。
- 首解路径已知的浪费（第三轮单列过，`7099beb` 一条没动，全部还在）：
  - `decodeInto` 的整表路径一次解 `nbest` 条、再截到 `kMaxCandidates`，实际只取前 8 条；
  - 每条候选各做一次 `toString()`；
  - `wideDecoded` 按 `nbest` 宽解，多数键根本用不到宽解结果；
  - 缺键回捞对每条候选重算一次 `encodeFullPinyin`；
  - `Corrector::segments` 一次生成 `limit` 个变体，多数键只用第一个。
- 判定线：`--gate-ms 8.00` 不动。判定只认 `--repeat 3` 的 `worst_p99`（三轮取最差），
  `--repeat 1` 的分桶只用于定位；`--repeat 3` 的 bucket 行只打末轮，别拿它当冷启动读数。

## 要做

1. 把 `7099beb` 的两个文件落到工作区，`./scripts/build.sh` 通过后跑
   `--repeat 3 --slow-top 25` 与 `--repeat 1 --slow-top 25`，先复现上面那组数字
   （`worst_p99` 8.2–9.3、`over8` 合计约 138）。复现不了就照实测写，别硬凑。
2. **先量后改**：拿慢串 `smsm bjyy zmyl zbhlm jiaosm gxqm` 把首解拆段计时——
   整句解码、`toString()` 转串、宽解、缺键回捞、切分变体、校正变体——各段毫秒与占比写进
   `docs/verification/b130-r4.md` §2。量不出来就先把计时打点加上再量，不许边猜边改。
3. 只压首解，只动 `src/core/pinyin_core.cpp`（允许加只读辅助），必要时动
   `tools/perf_probe.cpp` 的诊断输出；允许改 `7099beb` 已有的缓存结构。方向（按第 2 步的量表选，
   不要全上）：整表解码按实际取用条数收口、每条候选只转一次串、同读音串的 `encodeFullPinyin`
   复用、宽解与切分/校正变体按需生成。截断候选表时必须先确认线性/整句路径安全
   （24 条 `--keys` 与 `--report-diff` 零差异）。
4. `VERSION` 现读（本单落单时 `0.3.36`），第三位 +1。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- **不许改 `--gate-ms` 的判据、`p99` 的算法、`--repeat` 的语义**；不许把 `--repeat` 默认值改成
  只跑热路径；不许用 `--limit` 的抽样读数当验收（全量 11014 键）。
- 不许改日志、不许挑样本、不许为个别串加特例表。
- 不许改动候选条数与次序：24 条 `--keys` 与 `7099beb` 逐字节相同，`--report-diff moved=0`、
  `moved_out_of_top3=0`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 不关 issue（`Refs #53`，阶段 issue 由人决定何时关）。

## 交付物

- `src/core/pinyin_core.cpp` 的首解优化（必要时 `src/core/pinyin_core.h` 加私有辅助）。
- `VERSION` 第三位 +1。
- `docs/verification/b130-r4.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节），至少含：
  - 起点复现：`--repeat 3 --slow-top 25` 与 `--repeat 1 --slow-top 25` 全文，各带一行 `uptime`；
  - 分段计时表：6 条慢串 × 各段 ms 与占比；
  - 改后 `--repeat 3 --gate-ms 8.00` **连续三次**全文，每次前后各一行 `uptime`；三次都要 `gate=1`；
  - 改后 `--repeat 1` 的分桶表：`over8` 合计 ≤ 110，`len=4/5/6` 尽量到 0；
  - 24 条 `--keys` 与 `7099beb` 逐条 `diff` 的行数（0）；
  - `--report-diff`（`moved=0`、`moved_out_of_top3=0`）与 `--holdout 0.2` 的 `commits=/top1=/top3=` 两行；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv`（应 `total=38 pass=38`）；
  - `./scripts/build.sh` 末尾 8 行、`--deb` 出包行、`check-deb` 汇总行。
- `## 4. 结论` 逐条核对：三次 `--repeat 3` 是否都 `gate=1`；`over8` 合计从 138 降到多少；
  哪几段降了多少毫秒；24 条 `--keys` 是否 0 行差异；`moved` 是否为 0；38/38 是否仍过。

## 预算

最多 60 轮，构建最多 5 次。第 10 分钟前建 `docs/verification/b130-r4.md` 骨架（节标题 + 口径写满），
第 6 次 Bash 之前必须先有分段计时表；到预算还没进线就停，把实测数字与「还差多少条」写进结论，不硬撑。
