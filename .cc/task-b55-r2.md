# 任务：解析类召回落位——切分串当首选通道（第 2 轮，task-b55-r2，Refs #183）

closes: no

## 背景

第 1 轮（task-b55）45 分钟里跑了 190 次 Bash、30MB 日志，全程在 `/tmp/b55-scratch`
自建 `keys`/`segcost` 原型比候选落位，`src/` 零写入，被调度器判「代理未产出改动」出队。
本轮换节奏：先把 b42-r4 分支上已验证可用的代码整份取过来（一次重定向就够，不需要读代码、
不需要模拟），构建通过后再只改一处落位规则，之后每跑一次探针就填一段文档。

## 已核实事实

- 开工时 `origin/main` = `f4d389f`，`VERSION` = `0.2.37`。本单只动第三位。
- 自 r4 的 merge-base `bb2effa` 起，main 只改过 `CMakeLists.txt`（加 `huixin-coexist-probe`）。
  `src/pinyin_core.{h,cpp}`、`src/correction.{h,cpp}`、`tests/correction/cases.tsv`
  与 merge-base 逐字节相同，r4 这几个文件可以整份覆盖，不会冲掉 main 的其它改动。
- r4 分支 `origin/task/task-b42-r4-1211050657`（`b36599d`）改动：`VERSION`、
  `docs/verification/m9f.md`、`src/correction.cpp` +177、`src/correction.h` +9、
  `src/pinyin_core.cpp` +193、`src/pinyin_core.h` +9、`tests/correction/cases.tsv` +14。
- r4 已实现并在分支上构建通过：`Corrector::segments()`、`decodeInto(..., perVariant)`、
  `decodeWide()`、`appendSegmentCandidates()`（`src/pinyin_core.cpp:1372` 起）、
  `appendLooseCandidates()`。它缺的只是落位语义——切分候选一律接在列表末尾。
- 当前 main 的落位（`src/pinyin_core.cpp:981` `candidates()`）：原串候选先、切分 / 宽松 / 缩写
  依次接尾部。目标串在 main 上 `full_rank = -1`（没有合法候选）。
- 锚点（main `f4d389f`）：`kMaxCandidates` 51 行、`kMaxTotalCandidates` 56 行、
  `kMinAbbrevKeys`/`kMaxAbbrevKeys` = 216/217、`decodeInto` 914 行、`candidates()` 981 行、
  缩写补档从 1282 行起（查 `abbrevIndex_->find(keys_)`）。
- 开工实测基线（`--weights-dir build/m9-weights`）：

  ```text
  full:    commits=2818 top1=0.975 top3=0.996 miss=18 miss_parse=9 miss_dict=9
  full:    events=2836 top1_all=0.969 top3_all=0.990
  holdout: commits=547  top1=0.876 top3=0.962 miss=14 miss_parse=12
  holdout: events=561  top1_all=0.854 top3_all=0.938
  base:    commits=2744 top1=0.772 top3=0.948 miss=92
  ```

  探针基线：`huixin-session-probe` 35/35、`huixin-probe --cases` 20/20、
  `huixin-perf-probe` p99≈2.5ms、`huixin-settings --selftest` 45/45。
- 10 条目标（main 上 `full_rank` 全为 `-1`）：`smde→说明的`、`duoguimk→多轨模块`、
  `gogntogn→个哦概念图哦功能`、`fangjlai→放假来`、`fabyu→发布于`、`jaingquang→景区昂`、
  `sigjiao→四个角`、`doujais→都就爱上`、`dygwei→第一个为`。
  同串 `smde→什么的` 现在 `full_rank=0`，改落位时不许把它挤掉（绝对命中数只许不减）。
- `huixin-replay --report <tsv>` 列：`keys pinyin text logged_rank base_rank session_rank
  full_rank events top1_all top3_all mrr_all`；`--report-diff a.tsv b.tsv` 逐行列出名次变化，
  是本单证明「合法串没动」的指定工具（不许用 `paste` 人工数）。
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

   不要取 r4 的 `VERSION` 与 `docs/verification/m9f.md`。构建过就往下走。
2. 第 4 轮：建 `docs/verification/b55-r2.md` 骨架（七节标题 + §4 的空核对表），此后每跑完
   一组命令就填一段，不许留到最后一起写。
3. 采 `r-main.tsv`：本单开工时工作区里的 `./build/huixin-replay` 是 main 的二进制（r4 代码
   还没构建过）。若它已存在，立刻在未改代码前采：

   ```bash
   export TMPDIR=/tmp
   ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
       --mode full --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights --report r-main.tsv
   ```

   若二进制已因第 1 步重建（r4 代码），就先记下这一点，在文档里写明 `r-main.tsv` 的采样时点。
4. 改落位（`candidates()` 内，只改一处）：当 `!Corrector::isValidPinyin(keys_)` 且
   `abbrevIndex_->find(keys_)` 没命中时，把 `appendSegmentCandidates()` 解出的候选放到
   `cache_` **前部**，逐字碎片 / 宽 n-best / 裸串照旧接在后面；原来「原串碎片先、切分后」
   的顺序对这类串反过来。
   - 缩写串（2–6 字母、`abbrevIndex_` 命中）逐条顺序与 main 相同，切分不得插到它前面。
   - 合法串（`Corrector::isValidPinyin` 为真）一个字节不许变：候选顺序、纠错标记、
     `base_`/`ranked_` 对齐关系全部照旧。
   - 每个无效串的切分候选最多取 20 条，切法之间仍按 r4 的轮转合并，不许让最省的那一种吃光名额。
   - 若前置把 `top1_all`/`top3_all` 顶出门槛，允许改成「按切分串自身的 libime 词分与候选表
     同尺度比较后插入」，但同样不许退回一律接尾部（已判死），改法写进文档第 1 节。
5. `tests/correction/cases.tsv` 只追加：上面 10 条做成 `repair` 行（目标不是候选 0 时用
   `contains` 注释说明），另补 3 条 4–6 字母缩写串，已有行一行不改。
6. `VERSION` 第三位 +1：`0.2.37` → `0.2.38`；若开工时 main 已更高，以当时实值 +1。

## 不许

- 不写 `/tmp` 或任何仓库外的一次性 C++/Python 原型、不做候选落位模拟——第 1 轮就是这样
  烧掉整轮预算的。一切数字只来自 `./build/huixin-replay` 与 `./build/huixin-*-probe`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/correction.{h,cpp}`、`src/pinyin_core.{h,cpp}`、`tests/correction/cases.tsv`、
  `VERSION`、`docs/verification/b55-r2.md`。
- 不碰 `src/huixin.cpp`、`tools/`、`data/`、`CMakeLists.txt`、`assets/`。
- 不改排序权重、bigram、词库、学习与 undo 语义、双拼、标点、UI。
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
  - `./build/huixin-replay --report b55-r2.tsv` 里 10 条目标的 `keys/text/full_rank` 行；
  - `./build/huixin-replay --report-diff r-main.tsv b55-r2.tsv` 的完整输出；
  - 缩写串（2–6 字母、`abbrevIndex_` 命中）在 `r-main.tsv` 与 `b55-r2.tsv` 的 `full_rank` 对照表；
  - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 末行；
  - `./build/huixin-settings --selftest` 末行 `total=`（不许低于 45）；
  - `./scripts/build.sh --deb` 的包名一行 + `./scripts/check-deb.sh` 末行。
- `## 4. 结论` 逐条核对下表。

  | 指标 | 要求 |
  |---|---|
  | full `miss` | ≤ 12 |
  | full `miss_parse` | ≤ 3 |
  | full `top1`（commits） | ≥ 0.975 |
  | full `top3`（commits） | ≥ 0.996 |
  | full `top1_all`（events） | ≥ 0.969 |
  | full `top3_all`（events） | ≥ 0.990 |
  | holdout `top1_all` | ≥ 0.854 |
  | holdout `top3_all` | ≥ 0.938 |
  | `smde`/`duoguimk`/`gogntogn`/`fangjlai`/`fabyu`/`jaingquang` | `full_rank ≤ 2` |
  | `sigjiao`/`doujais`/`dygwei` | 允许仍为 `-1`，但文档给出切分串解码前 5 条 |
  | `--report-diff` | 只出现无效串的键；任何合法串名次变化即判失败 |
  | 缩写串候选顺序 | 与 main 逐条相同 |
  | `huixin-probe --cases` | `fail=0`，新增行全过 |
  | session-probe | 35/35 |
  | p99 | ≤ 8 ms |
  | `settings --selftest` | ≥ 45 |
  | `check-deb.sh` | 全过 |

## 预算

最多 16 轮，构建最多 3 次。第 3 轮前五个文件必须落地并构建过；第 4 轮前文档骨架存在；
第 10 轮前 6 条目标 `full_rank ≤ 2`；到预算没做到就交判死说明与本轮实测数字，不硬撑。
