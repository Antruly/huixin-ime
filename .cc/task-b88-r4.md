# 任务：长句按键延迟收口——先量清剩余热点，再砍 candidates() 重建链（task-b88-r4，Closes #788）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第 1 轮 PR #790（`faf486e`）只改 `decodeFragment()`，硬指标未达，已关闭。
第 2 轮 task-b88-r2 交付自检三轮未过（验收文档骨架 + 计时钩子残留），分支 `1c83bd4` 是半成品。
第 3 轮 PR #798（`44f1c10`）按 `task-b88-r3.md` 改了 `Corrector::segments` 的 DP 行缓存、
`splitValid`/`alignCost` 去堆分配、`kDecodeCacheCap` 32→256，**候选逐字节不变但只降了 8–12%**，
硬指标仍差约 40%，已打回关闭（分支保留可参考）。

第 3 轮教训：只缓存了 DP 行，`candidates()` 里占大头的 `decodeInto()` 整串重解、
`appendLooseCandidates()` 的 `wideDecoded()`、`missingKeyTargets()` 每键逐位插 26 字母探测等
都还没动——`src/core/pinyin_core.cpp` 的 diff 只有两行。本单必须先把剩余耗时占比量出来，
按实测占比排优先级，再决定改哪几条。

这是 b88 最后一轮自动开发；仍不达标就交人定判据，不降线、不换口径。

## 已核实事实

- `origin/main` = `fdaac65`（在 `be07b56` 之后只多了 `docs/cc/task-b142.md`），`VERSION=0.3.38`。
- 语料固定：`tests/perf/gen_buckets.py --seed 20261215 --per-bucket 120` 生成的 7 个 `n*.jsonl`
  首尾相接得到 `combined.jsonl`（840 commit / 16680 样本，
  `sha256=d574c9e2ad84ddb94e81485c639c6e20063f5054a86675440e4f9c233d68797e`）。
- 审查侧同一窗口复跑 `huixin-perf-probe --buckets --repeat 1`（main 引擎 + r3 的 probe）：
  `total p95=14.19ms p99=20.66ms`；`commit_length 17-24 p95=15.98 p99=22.89`、
  `25+ p95=13.67 p99=20.34`；`prefix_length 9-16 p95=19.73 p99=26.02`、`1-8 p99=13.75`。
- 第 3 轮分支（`44f1c10`，同一份语料、同一窗口）实测：
  `total p95=12.72ms p99=18.87ms`；`commit_length 17-24 p95=14.10 p99=21.06`、
  `25+ p95=12.18 p99=18.80`（60% 线是 8.20 / 12.20）；
  `prefix_length 9-16 p95=17.77 p99=23.38`（60% 线是 11.84 / 15.61）；`1-8 p99=13.58`。
- 第 3 轮 diff 只动了 `src/core/correction.{h,cpp}`（166 行）与 `src/core/pinyin_core.{h,cpp}`（6 行）：
  `appendSegmentCandidates()` 走带缓存的 `corrector_->segments()`，`kDecodeCacheCap` 32→256；
  `decodeInto()`、`appendLooseCandidates()`、`missingKeyTargets()`、`variants()` 未动。
- 第 2 轮曾量过 `candidates()` 内部占比：串长 8 时 `appendSegmentCandidates` +
  `appendLooseCandidates` 那块占 70%，串长 12 / 16 占 64%；其次是修键 `variants` 约 8%、
  换位补读约 10–15%。第 3 轮把 DP 缓存掉之后，需要重新量一次剩余占比。

## 要做

1. **先量后改**：在临时插桩下（可用计数器或 `steady_clock` 累计，但交付前必须全部删掉）
   量出第 3 轮之后、第 8–16 键里剩余耗时的前三块及各自占比；把改前/改后分键表和这份占比表
   贴进 `docs/verification/b88-r4.md` §3。按实测占比选前两块做跨键复用，不要凭猜。
2. 在 `candidates()` 重建链路上做跨键增量复用，让新键只做新增部分的计算。可按实测选择：
   - `decodeInto()` 保留上一键的 `libime::PinyinContext`（`scratch_`）并只追加新键，
     避免 `scratch_->clear(); scratch_->type(keys)` 每键整串重解；注意结果与整串重解逐字节相同；
   - `appendLooseCandidates()` 的 `wideDecoded()` 按前缀复用上一键的宽解结果；
   - `missingKeyTargets()` 按前缀缓存，避免每键对每个位置重插 26 个字母；
   - `variants()` 修键/换位结果按长度前缀复用。
   第 3 轮的 `SegmentDpCache` 可以保留或替换，但不得退步。
3. **候选输出逐字节不变**：≤16 键 24 串 `md5sum` 24/24 相同，三条长串首条候选与 main 相同，
   `--report-diff` `moved=0 moved_out_of_top3=0`，session 探针 38/38，holdout top1 不低于 main。
4. **验收目标（不降线）**：
   - `17-24` / `25+`（commit 长度）p95、p99 都 ≤ main 的 60%；
   - `9-16`（前缀长度）p95、p99 ≤ main 的 60%；`1-8` 档 p99 ≤ main + 0.50 ms；
   - 第 17 键以后每键 p95 ≤ main + 0.50 ms；
   - 绝对 ≤8.00 ms 仍是记录项（#759 另案）。
   改前 main 基线必须用同一份 `combined.jsonl`、同一窗口、`--repeat 3` 取最差或三轮都贴，
   中间贴 `/proc/pressure/cpu` 与 `/proc/pressure/io` 各两行；`--buckets` 四档
   （commit 长度 + 前缀长度）改前/改后完整原始行。
5. **文档边测边写**，不留空：开工先建 `docs/verification/b88-r4.md`（`## 1. 口径`、`## 2. 改了什么`、
   `## 3. 原始输出`、`## 4. 结论`），每测完一组立刻把围栏代码块贴进 §3。
   收尾自查 `grep -nE '待填|本节要放什么|待补原始输出|此处待补' docs/verification/b88-r4.md` 无输出，
   `grep -c '^```' docs/verification/b88-r4.md` 至少 2，`./scripts/build.sh` 与
   `./scripts/check-delivery.sh origin/main` 都通过。
6. **不留调试钩子**：交付的 `src/` 不得含 `fprintf(stderr, ...)` 计时、环境变量开关或死代码；
   收尾 `git diff origin/main -- src/ | grep -nE 'P5LEN|getenv|steady_clock.*fprintf'` 无输出。

## 不许

- 不改 `kMaxRepairableKeys` / `kMaxCodaKeys` / `kMaxMixedKeys` / `kMaxAbbrevKeys` 等上限来「砍掉慢分支」，
  候选会变。
- 不改 `≤16` 键的候选输出；不改 `tests/session/cases.tsv` 现有期望；不改 `--gate-ms` 默认值；
  不改判定线口径。
- 不动 `data/`、`CMakeLists.txt`；不把第 1 轮 `src/` 那 88 行带回来。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 除 `tools/perf_probe.cpp` 的 `--buckets` 报表外，不新增任何调试输出或环境变量开关。
- 不用 `/tmp` 一次性脚本做长分析；诊断改动进 `tools/perf_probe.cpp` 或留成临时插桩并在交付前删除。

## 交付物

- `src/core/pinyin_core.cpp`（+ `.h` 若新增成员）/ `src/core/correction.{h,cpp}`：
  `candidates()` 重建链路的跨键增量复用（按量出的热点优先，不限于列出的四条）。
- `tools/perf_probe.cpp`：`--buckets`（commit 长度 + 前缀长度两组诊断行）；`tests/perf/gen_buckets.py`。
- `VERSION` 第三位 +1（开工时 `cat VERSION` 现读再 +1；现在是 `0.3.38`）。
- `docs/verification/b88-r4.md`，必须有 `## 3. 原始输出`：
  - 剩余热点占比表（第 3 轮之后、第 8–16 键，前三块及占比）；
  - 分键表（改前 main、改后各一份，同一份 `combined.jsonl`、同一窗口，中间贴 pressure 快照）；
  - `--buckets` 四档（commit 长度 + 前缀长度）改前/改后完整原始行；
  - 三条长串首条候选改后原样输出；
  - ≤16 键 24 串 `md5sum` 改前/改后两列，`differ=0 total=24`；
  - `huixin-replay --mode full --report a.tsv` / `b.tsv` 的 `--report-diff` 汇总行；
  - `--mode full --holdout 0.2 --report` 的 `commits=/top1=/top3=` 行；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv | tail -1`；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb | tail -1`、`./scripts/check-deb.sh … | tail -1`（36/36）。
- `## 4. 结论` 逐条核对验收点，每条指到 §3 的具体输出行。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 45 轮，构建最多 4 次。

**第 1 次写文件之前先建 `docs/verification/b88-r4.md` 骨架**（四节标题与口径写满），再动 `src/`；
第 10 轮之前贴出剩余热点占比表与改前基线分键表，第 20 轮之前必须改过 `src/` 并跑出一次前后分键表。
每测完一组立刻写入 §3，不要最后补；收尾前跑占位检查与 `check-delivery.sh origin/main`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失或仍是骨架时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
