# 任务：长句按键延迟收口——8–16 键重建路径去重复计算（task-b88-r3，Closes #788）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第 1 轮 PR #790（`faf486e`）只改了 `decodeFragment()`（`mixedSplit()` 的混输片段），
17+ 桶 p95/p99 与 main 基本持平，硬指标「≤ main 的 60%」未达，已关闭。

第 2 轮 task-b88-r2（分支 `task/task-b88-r2-1215192215`，半成品提交 `1c83bd4`）连续 3 次构建门禁
都没过：交付自检三轮都报「验收文档还是骨架」——`docs/verification/b88-r2.md` 的 §2–§4 始终是
「（待填）」，没有一段围栏代码块；代理把约 85 分钟、212 次 Bash 全花在临时插桩计时上，
`src/core/pinyin_core.cpp` 还留着 `p5::` 计时钩子（`fprintf(stderr, "P5LEN ...")`）。
该分支是半成品：不要整支合，也不要带着计时钩子进交付；只可参考其方向并自行验证。

第 1 轮把 >16 键当瓶颈是错的：按按键序号分桶实测，第 17 键起每键 p95 只有 1.5–2.7 ms，
真正慢的是第 4–16 键（每键 p95 随前缀长度涨到 24.93 ms）。`--buckets` 按 commit 最终长度分档，
把长串的前 16 键样本都算进 `17-24` / `25+` 档，才显得「17 键以上慢」。
所以本单必须改 8–16 键的重建路径，只改 >16 键的路径达不到验收线。

## 已核实事实

- `origin/main` = `be07b56`，`VERSION=0.3.38`（`be07b56` 相比第 2 轮基线 `731192f` 只多
  `tools/learn_report` 的 b141 改动，引擎与性能口径相同）。
- 同一份 `combined.jsonl`（`tests/perf/gen_buckets.py` 固定 seed 生成，840 commit / 16680 样本，
  sha256 与第 1 轮 §3.1 相同），按按键序号在 main 上实测：

```text
按键序号   p50(ms)  p95(ms)
1          1.11     1.90
4          3.93     7.68
5          1.27     8.00
6          1.44     9.40
8          5.63     12.09
9          6.21     13.44
11         7.89     15.59
12         2.02     17.90
13         9.37     19.46
14         6.93     21.57
15         11.88    23.24
16         10.69    24.93
17         1.07     2.46
18         0.88     2.32
20         1.29     2.60
24         1.27     2.75
25         0.55     1.61
32         0.64     ~1.65
40         0.66     ~1.62
```

  第 17 键起每键 p95 只有 1.5–2.7 ms，16 键以内每键 p95 随长度涨到 24.93 ms。
- `candidates()` 内部耗时占比（第 2 轮分支临时计时，120 commit 累计，仅用于定位占比）：
  串长 8 总 431.8 ms，`mixedSplit` 之后到原串填充之前的块（`appendSegmentCandidates` +
  `appendLooseCandidates`）303.6 ms（70%）；串长 12 总 687.7 ms / 该块 440.0 ms（64%）；
  串长 16 总 950.2 ms / 该块 608.8 ms（64%）。其次是修键 `variants` 约 8%、换位补读约 10–15%。
  先攻 `appendSegmentCandidates` / `appendLooseCandidates` 这条重建链。
- 原因在 `src/core/pinyin_core.cpp`：`candidates()`（`:2533`）每键 `cacheValid_=false` 全量重建；
  `kMaxRepairableKeys = 16`（`:139`）把修键变体、换位补读、容错切分、宽解/宽松候选、
  少键回捞全卡在 16 键以内，这些分支在 17 键起全部早退；而 4–16 键每键都会重跑：
  `decodeInto()`（`:1984`）每次 `scratch_->clear(); scratch_->type(keys)` 整串重解、
  `appendSegmentCandidates()`（`:3892`）每次调 `corrector_->segments(decodeKeys, …)` 做整串 DP、
  `appendLooseCandidates()`（`:4145`）`wideDecoded()` 宽解、`missingKeyTargets()`（`:2207`）逐位插 26 个字母探一遍。
- 第 2 轮分支 `1c83bd4` 里有 `Corrector::segments(keys, limit, SegmentDpCache&)` 的跨键 DP 行缓存雏形
  （`src/core/correction.{h,cpp}`）+ `kDecodeCacheCap 32→256`，没测过正确性与收益。
- 可回收的现成件：`git show faf486e:tests/perf/gen_buckets.py` 与
  `git show faf486e:tools/perf_probe.cpp` 里的 `--buckets`（按 commit 长度分档）本身没缺陷，
  直接取回当基线报表；`src/` 的改动不要带回来。

## 要做

1. 取回 `tests/perf/gen_buckets.py` 与 `tools/perf_probe.cpp` 的 `--buckets`，并给 `--buckets`
   再加一组按**本键敲完后的前缀长度**分档的报表行（`1-8` / `9-16` / `17-24` / `25+`），
   保留原有 `commit_length=n` 行与默认输出、`--gate-ms` 默认值 8.00、退出码语义不变。
2. 先定位再改：按实测找出第 8–16 键里谁占大头（`appendSegmentCandidates` 的整串切分 DP、
   `appendLooseCandidates` 的 `wideDecoded`、`decodeInto` 的整串重解、换位补读、修键 variants），
   把前后分键表贴进文档。改动必须落在 `candidates()` 重建链路上，做跨键的增量复用
   （例如 `Corrector::segments` 的 DP 行按前缀缓存、`decodeInto` 的可变长前缀
   `libime::PinyinContext`、`wideDecoded` / `segments` 的按前缀结果复用），不许只改 `decodeFragment()`。
3. **候选输出逐字节不变**：≤16 键 24 串 `md5sum` 24/24 相同，三条长串首条候选与 main 相同，
   `--report-diff` `moved=0 moved_out_of_top3=0`，session 探针 38/38。性能收益要来自减少重复解码，
   不是改结果。
4. **文档边测边写，不许留空**：开工先建 `docs/verification/b88-r3.md`（`## 1. 口径`、`## 2. 改了什么`、
   `## 3. 原始输出`、`## 4. 结论` 标题写齐）；每完成一组测量立刻把原始输出（围栏代码块）粘进 §3，
   不要攒到最后。收尾前自己跑一遍：
   `grep -nE '待填|本节要放什么|待补原始输出|此处待补' docs/verification/b88-r3.md` 必须无输出，
   `grep -c '^```' docs/verification/b88-r3.md` 至少 2；
   `./scripts/build.sh` 与 `./scripts/check-delivery.sh origin/main` 必须都通过。
5. **不留调试钩子**：临时计时可以随后删掉，交付的 `src/` 不得含 `fprintf(stderr, ...)` 计时、
   环境变量调试开关或死代码。收尾用 `git diff origin/main -- src/ | grep -nE 'P5LEN|getenv|steady_clock.*fprintf'`
   自查无输出。

## 不许

- 不改 `kMaxRepairableKeys` / `kMaxCodaKeys` / `kMaxMixedKeys` / `kMaxAbbrevKeys` 等上限来「砍掉慢分支」，
  候选会变。
- 不改 `≤16` 键的候选输出；不改 `tests/session/cases.tsv` 现有期望；不改 `--gate-ms` 默认值。
- 不动 `data/`、`CMakeLists.txt`；不把第 1 轮 `src/` 那 88 行带回来。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 除 `--buckets` 报表外，不新增任何调试输出或环境变量开关。
- 不用 `/tmp` 一次性脚本做长分析；诊断改动进 `tools/perf_probe.cpp` 的 `--buckets`，不要留调试钩子。

## 交付物

- `src/core/pinyin_core.cpp`（+ `.h` 若新增成员）：8–16 键重建路径的跨键复用。
- `tools/perf_probe.cpp`：`--buckets`（commit 长度 + 前缀长度两组诊断行）；`tests/perf/gen_buckets.py`。
- `VERSION` 第三位 +1（开工时 `cat VERSION` 现读再 +1；现在是 `0.3.38`）。
- `docs/verification/b88-r3.md`，必须有 `## 3. 原始输出`：
  - 分键表（改前 main、改后各一份，同一份 `combined.jsonl`、同一窗口，中间贴 `/proc/pressure/cpu` 与 `/proc/pressure/io` 各两行）；
  - `--buckets` 四档（commit 长度）改前/改后完整原始行（含 `1-8` / `9-16` / `17-24` / `25+`）；
  - 三条长串首条候选改后原样输出；
  - ≤16 键 24 串 `md5sum` 改前/改后两列，`differ=0 total=24`；
  - `huixin-replay --mode full --report a.tsv` / `b.tsv` 的 `--report-diff` 汇总行；
  - `--mode full --holdout 0.2 --report` 的 `commits=/top1=/top3=` 行；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv | tail -1`；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb | tail -1`、`./scripts/check-deb.sh … | tail -1`（36/36）。
- `## 4. 结论` 逐条核对验收点，每条指到 §3 的具体输出行。

验收（同窗口配对，`--repeat 3` 取最差或三轮都贴）：

- `17-24` / `25+` 两档（commit 长度）p95、p99 都 ≤ main 的 60%；
- `9-16` 档（前缀长度）p95、p99 ≤ main 的 60%；`1-8` 档 p99 不高于 main + 0.50 ms；
- 第 17 键以后每键 p95 不高于 main + 0.50 ms；
- 绝对 ≤8.00 ms 仍是记录项（#759 另案），不加宽判定线。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 45 轮，构建最多 4 次。

**第 1 次写文件之前先建 `docs/verification/b88-r3.md` 骨架**（四节标题与口径写满），再动 `src/`；
第 8 轮之前贴出改前基线分键表，第 15 轮之前必须改过 `src/` 并跑出一次前后分键表。
每测完一组立刻写入 §3，不要最后补；收尾前跑占位检查与 `check-delivery.sh origin/main`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失或仍是骨架时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
