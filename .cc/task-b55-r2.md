# 任务：解析类召回落位——切分与宽松两路前置（第 2 轮，task-b55-r2，Refs #183）

closes: no

## 背景

第 1 轮（task-b55）45 分钟跑了 190 次 Bash、30MB 日志，全程在 `/tmp` 自建原型比落位，
`src/` 零写入，被判「代理未产出改动」出队。b42 第 4 轮（`task/task-b42-r4-1211050657`，
`b36599d`）已经把 `Corrector::segments()`、`decodeWide()`、`appendSegmentCandidates()`、
`appendLooseCandidates()` 全部实现并在分支上构建通过，缺的只是落位语义。

本轮先把 r4 的五个文件整份取过来（`git show` 一次重定向，不读代码、不做模拟），
构建通过后再只改一处落位，之后每跑完一组命令就填一段文档。

**本轮门槛按 #183 正文的验收表判**（`miss ≤14`、`miss_parse ≤5`、`top1 ≥0.967`、
`top3 ≥0.995`），另加「合法串零位移」与「目标必须离开 -1 并进前 3」。不要求
「6 条目标全部 `full_rank ≤2`」——审查实测这条靠改落位够不到，理由见下。

## 已核实事实

- 审查开工时 `origin/main` = `5578136`，`VERSION` = `0.2.37`。本单只动第三位。
- r4 分支 `origin/task/task-b42-r4-1211050657`（`b36599d`），merge-base `bb2effa`。
  自 `bb2effa` 起 main 改过 `CMakeLists.txt`、`src/global_learner.*`、`tools/*`、
  `docs/*` 等 42 个文件，但本单要覆盖的五个文件与 merge-base **逐字节相同**
  （`git rev-parse` 三个对象一致，已实测）：
  `src/correction.h`、`src/correction.cpp`、`src/pinyin_core.h`、
  `src/pinyin_core.cpp`、`tests/correction/cases.tsv`。
- 审查已实测：把 r4 这五个文件覆盖到 `5578136` 后 `./scripts/build.sh` 通过（本机 15 s）。
  所以第 1 步取完代码必然能构建，构建不过就是自己改坏了。
- r4 代码在 `5578136` 上的实测数字（审查跑，`--weights-dir build/m9-weights`）：

  ```text
  full:    commits=2824 top1=0.973 top3=0.994 miss=12 miss_parse=3 miss_dict=9
  events=2836 top1_all=0.969 top3_all=0.990
  holdout: commits=551  top1=0.869 top3=0.955 miss=10
  report-diff r-main vs r-r4: a_top1=2760 b_top1=2760  a_top3=2820 b_top3=2820
                              a_miss=53  b_miss=47   moved=6 moved_out_of_top3=0
  ```

  `top1` 从 0.975 掉到 0.973 是 +6 条新定位事件的**分母稀释**，绝对命中数一条没少
  （`--report-diff` 的 `a_top1=b_top1=2760`、`moved_out_of_top3=0` 是证据）。
  本轮要拿回 `top3 ≥0.995`，得让至少 3 条目标真的进前 3（`0.995 × 2824 = 2810`，
  r4 现在是 2807）。
- 目标在 r4 候选表里的位置与来源（`./build/huixin-probe --keys`，审查实测）：

  | 键 | 目标 | r4 名次 | 来源通道 |
  |---|---|---|---|
  | `gogntogn` | 个哦概念图哦功能 | 41 | 宽松组第 **1** 条 |
  | `fabyu` | 发布于 | 21 | 切分组第 **1** 条 |
  | `duoguimk` | 多轨模块 | 33 | 宽松组第 2 条 |
  | `fangjlai` | 放假来 | 43 | 宽松组第 3 条 |
  | `smde` | 说明的 | 44 | 宽松组第 4 条 |
  | `jaingquang` | 景区昂 | 35 | 切分组第 6 条 |
  | `sigjiao` / `doujais` / `dygwei` | 四个角 / 都就爱上 / 第一个为 | 不在表内 | 解不出 |

  **关键**：`smde`、`duoguimk`、`gogntogn`、`fangjlai` 四条走的是
  `appendLooseCandidates()`→`decodeWide()`（探针里 `rule=-`），只有 `fabyu`、
  `jaingquang` 走 `appendSegmentCandidates()`（`rule=segment`）。
  上一版任务单只让前置 `appendSegmentCandidates()`，那 4 条一条都动不了。
- 学习权重里只有 `smde → 什么的 1.0`（`build/m9-weights/learning/weights.tsv`），
  六个目标都没有学习权重，`rerank()` 不会把它们提上来。所以只能靠整组前置，
  且 `说明的` 在宽松组内排第 4、`景区昂` 在切分组内排第 6——
  **「6 条全进前 2」靠落位做不到**，本轮不设这条门槛。
- `smde → 什么的` 现在是 `full_rank=0`。整组前置会让它掉出前 4，这是预期，
  但必须在文档里写清掉了多少、`--report-diff` 里只允许出现无效串的键。
- 锚点（`5578136`）：`kMaxCandidates` 51 行、`kMaxTotalCandidates` 56 行、
  `kMinAbbrevKeys`/`kMaxAbbrevKeys` = 216/217、`decodeInto` 914 行、
  `candidates()` 981 行、`rerank()` 1273 行、`appendSegmentCandidates()` 从
  1323 行调用、定义在 1372 行、`appendLooseCandidates()` 定义在 1466 行、
  缩写补档从 1282 行起（查 `abbrevIndex_->find(keys_)`）。
- 探针基线（`5578136`）：`huixin-session-probe` 35/35、`huixin-probe --cases` 20/20、
  `huixin-perf-probe` p99 ≈2.4 ms、`huixin-settings --selftest` 45/45。
- 跑 replay 前 `export TMPDIR=/tmp`；`--mode full` 的权重目录必须指到
  `/home/zwy/dev/huixin-ime/build/m9-weights`（只在主工作区存在，指空目录会塌到 top1≈0.79）。

## 要做

1. 第 1–3 轮：取 r4 的五个文件，别读、别分析：

   ```bash
   for f in src/correction.h src/correction.cpp src/pinyin_core.h src/pinyin_core.cpp \
            tests/correction/cases.tsv; do
     git show origin/task/task-b42-r4-1211050657:$f > $f
   done
   ./scripts/build.sh
   ```

   不要取 r4 的 `VERSION` 与 `docs/verification/m9f.md`。
2. 第 4 轮：建 `docs/verification/b55-r2.md` 骨架（七节标题 + §4 的空核对表），
   此后每跑完一组命令就填一段，不许留到最后一起写。
3. 采 `r-main.tsv`：第 1 步之前若 `./build/huixin-replay` 还是 main 的二进制，
   先采一次；若已重建，就记下采样时点并在文档里写明。

   ```bash
   export TMPDIR=/tmp
   ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
       --mode full --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights --report r-main.tsv
   ```

4. 改落位（`candidates()` 内，只改这一处语义）：当 `!Corrector::isValidPinyin(keys_)`
   且 `abbrevIndex_->find(keys_)` 没命中时，把**切分组与宽松组两路**写出的候选
   放到 `cache_` 前部（各自组内顺序照旧，`ranked_`/`originIndex_` 同步对齐）；
   原来「原串碎片先、切分/宽松后」的顺序对这类串反过来。
   - `appendLooseCandidates()` 必须一起前置：`smde`、`duoguimk`、`gogntogn`、
     `fangjlai` 四条目标只存在于宽松组，只前置切分组等于什么都没改。
   - 缩写串（2–6 字母、`abbrevIndex_` 命中）逐条顺序与 main 相同，两路都不得插到它前面。
   - 合法串（`Corrector::isValidPinyin` 为真）一个字节不许变：候选顺序、纠错标记、
     `base_`/`ranked_` 对齐关系全部照旧。
   - 每个无效串的前置条目最多取 20 条，切法之间仍按 r4 的轮转合并。
   - 若前置后 `top3` 仍然不到 0.995，允许把学习权重与上下文打分作用到这两组候选上
     （即让它们进 `rerank()` 的输入而不是补零占位），改法写进文档第 1 节。
5. `tests/correction/cases.tsv` 只追加：上面 9 条做成 `repair` 行（目标不是候选 0 时用
   `contains` 注释说明），另补 3 条 4–6 字母缩写串，已有行一行不改。
6. `VERSION` 第三位 +1：`0.2.37` → `0.2.38`；若开工时 main 已更高，以当时实值 +1。

## 不许

- 不写 `/tmp` 或任何仓库外的一次性 C++/Python 原型、不做候选落位模拟。
  一切数字只来自 `./build/huixin-replay` 与 `./build/huixin-*-probe`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/correction.{h,cpp}`、`src/pinyin_core.{h,cpp}`、`tests/correction/cases.tsv`、
  `VERSION`、`docs/verification/b55-r2.md`。
- 不碰 `src/huixin.cpp`、`tools/`、`data/`、`CMakeLists.txt`、`assets/`。
- 不改排序权重表、bigram、词库、学习与 undo 语义、双拼、标点、UI。
- 不针对评测集：不把具体键值、具体词写进任何表或 `if (keys == "...")` 分支。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `src/correction.{h,cpp}`、`src/pinyin_core.{h,cpp}`：主解码落位。
- `tests/correction/cases.tsv` 追加行。
- `docs/verification/b55-r2.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-probe --cases tests/correction/cases.tsv` 末行 `total=`；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 末行 `total=`；
  - `./build/huixin-replay` 的 full / full `--holdout 0.2` / base 三行 `commits=` 与三行 `events=`；
  - `./build/huixin-replay --report b55-r2.tsv` 里 9 条目标的 `keys/text/full_rank` 行；
  - `./build/huixin-replay --report-diff r-main.tsv b55-r2.tsv` 的完整输出；
  - `./build/huixin-probe --keys smde`（`什么的` 的新名次）、`--keys fabyu`、`--keys jaingquang`
    的前 8 条，证明目标落到哪一位；
  - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 末行；
  - `./build/huixin-settings --selftest` 末行 `total=`（不许低于 45）；
  - `./scripts/build.sh --deb` 的包名一行 + `./scripts/check-deb.sh` 末行。
- `## 4. 结论` 逐条核对下表。

  | 指标 | 要求 |
  |---|---|
  | full `miss` | ≤ 14 |
  | full `miss_parse` | ≤ 5 |
  | full `top1`（commits） | ≥ 0.967 |
  | full `top3`（commits） | ≥ 0.995 |
  | full `top1_all`（events） | ≥ 0.969（不许低于 main `5578136`） |
  | full `top3_all`（events） | ≥ 0.990（不许低于 main `5578136`） |
  | `--report-diff` | `moved_out_of_top3=0`；`b_top3 ≥ a_top3 + 3`；合法串零位移 |
  | 9 条目标 | 全部离开 `-1`；≥2 条进第 1；≥4 条进前 3 |
  | `smde → 什么的` | 允许被 `说明的` 顶掉，但要在文档里写清新名次 |
  | 缩写串候选顺序 | 与 main 逐条相同 |
  | `huixin-probe --cases` | `fail=0`，新增行全过 |
  | session-probe | 35/35 |
  | p99 | ≤ 8 ms |
  | `settings --selftest` | ≥ 45 |
  | `check-deb.sh` | 全过 |

  留出段 `top1 ≥ 0.881` 不在本单门槛内：main 现在也只有 0.876、r4 是 0.869
  （绝对命中数没掉，是分母涨了）；b56 复核已判定这是留出段排序泛化缺口，
  由人决定是否另开校准单。文档里必须把 holdout 三个数字原样贴出来，不许省。

## 预算

最多 16 轮，构建最多 3 次。第 3 轮前五个文件必须落地并构建过；第 4 轮前文档骨架存在；
第 10 轮前 4 条目标进前 3；到预算没做到就交判死说明与本轮实测数字，不硬撑。
