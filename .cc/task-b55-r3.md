# 任务：解析类召回落位——两路前置（第 3 轮，task-b55-r3，Refs #183）

closes: no

## 背景

前两轮都在这单上卡在**不写代码**：第 1 轮 45 分钟 190 次 Bash、全程 `/tmp` 自建原型；
第 2 轮把 b42-r4 的五个文件整份搬了过来、VERSION 也升了，但落位一行未改，
验收文档 §3/§4 全是「（待填）」，PR 已关（#415，分支 `task/task-b55-r2-1211130902` 保留）。

本轮把落位改法写成可直接照抄的代码片段（见「要做」第 3 条）。不需要再读代码、不需要模拟，
第 3 轮前必须把这个片段落进 `src/pinyin_core.cpp`。

## 已核实事实

- 开工时 `origin/main` = `b72d058`，`VERSION` = `0.2.37`。本单只动第三位。
- b42-r4 分支 `origin/task/task-b42-r4-1211050657`（`b36599d`）的五个文件在 main 上
  自 merge-base `bb2effa` 起零改动，可整份覆盖；第 2 轮已实测覆盖后 `./scripts/build.sh` 通过。
- r4 代码在 main 上的实测（第 2 轮采）：
  `full commits=2824 top1=0.973 top3=0.994 miss=12 miss_parse=3 miss_dict=9`、
  `events=2836 top1_all=0.969 top3_all=0.990`、`holdout commits=551 top1=0.869`、
  `report-diff moved=6 moved_out_of_top3=0`。
  `top3` 门槛 `0.995 × 2824 = 2810`，r4 现在 2807——**要让至少 3 条目标真进前 3**。
- 目标在 r4 候选表里的位置与来源（`huixin-probe --keys` 实测）：

  | 键 | 目标 | r4 名次 | 来源通道 |
  |---|---|---|---|
  | `gogntogn` | 个哦概念图哦功能 | 41 | 宽松组第 1 |
  | `fabyu` | 发布于 | 21 | 切分组第 1 |
  | `duoguimk` | 多轨模块 | 33 | 宽松组第 2 |
  | `fangjlai` | 放假来 | 43 | 宽松组第 3 |
  | `smde` | 说明的 | 44 | 宽松组第 4 |
  | `jaingquang` | 景区昂 | 35 | 切分组第 6 |

  六条里四条走 `appendLooseCandidates()`（探针里 `rule=-`），只有 `fabyu`、`jaingquang`
  走 `appendSegmentCandidates()`。**两路都要前置**，只前置切分组四条都不动。
- 学习权重里只有 `smde → 什么的 1.0`，六个目标都没有学习权重，`rerank()` 提不上来。
  所以「6 条全进前 2」做不到，本轮不设这条门槛；要的是 ≥3 条进前 3。
- `smde → 什么的` 现在是 `full_rank=0`。整组前置会让它掉名次，允许，但要在文档写清新名次，
  且 `--report-diff` 里只允许出现无效串的键。
- 锚点（`b72d058`）：`kMaxCandidates` 51 行、`kMinSegmentKeys` 见 `src/pinyin_core.cpp` 常量区、
  `decodeInto` 914 行、`candidates()` 981 行、`appendSegmentCandidates()` 定义 1372 行、
  `appendLooseCandidates()` 定义 1466 行、尾部两路调用在 1320 行附近（注释为
  「解析类召回：整表排定之后再补」）。
- 跑 replay 前 `export TMPDIR=/tmp`；`--mode full` 的权重目录必须指到
  `/home/zwy/dev/huixin-ime/build/m9-weights`。

## 要做

1. 第 1 轮：取 r4 的五个文件，不读、不分析：

   ```bash
   for f in src/correction.h src/correction.cpp src/pinyin_core.h src/pinyin_core.cpp \
            tests/correction/cases.tsv; do
     git show origin/task/task-b42-r4-1211050657:$f > $f
   done
   ./scripts/build.sh
   ```

   不取 r4 的 `VERSION` 与 `docs/verification/m9f.md`。
2. 第 2 轮：建 `docs/verification/b55-r3.md` 骨架（七节标题），之后边跑边填。
   采样 tsv 一律写 `/tmp/`，不许入库。
3. 第 3 轮：改 `src/pinyin_core.cpp` 的 `candidates()`，只改这一处。

   (a) 在「原始串照旧占满 kMaxCandidates」那句之前插入：

   ```cpp
   // 无效串且不是缩写：切分与宽松两路先落位，原串的逐字碎片退到后面。
   // 合法串、缩写串（abbrevIndex_ 命中）、带分隔符的串一个字节不变。
   const bool frontLoad =
       corrector_ && !Corrector::isValidPinyin(decodeKeys) &&
       decodeKeys.size() >= kMinSegmentKeys &&
       decodeKeys.size() <= kMaxRepairableKeys &&
       keys_.find(kKeySeparator) == std::string::npos &&
       !(abbrevIndex_ != nullptr &&
         abbrevIndex_->find(keys_) != abbrevIndex_->end());
   if (frontLoad) {
       appendSegmentCandidates(decodeKeys);
       appendLooseCandidates(decodeKeys);
       for (const auto &candidate : cache_) {
           seen.insert(candidate.text);
       }
       // 前置时 ranked_ 只可能拿到半截占位；清空保持「为空或与列表同长」。
       ranked_.clear();
   }
   ```

   (b) 把尾部那两行（注释「解析类召回：整表排定之后再补，接在列表末尾」下的
   `appendSegmentCandidates(decodeKeys);` 与 `appendLooseCandidates(decodeKeys);`）包成：

   ```cpp
   if (!frontLoad) {
       appendSegmentCandidates(decodeKeys);
       appendLooseCandidates(decodeKeys);
   }
   ```

   (c) 若 `kMinSegmentKeys` 与 `kMaxRepairableKeys` 在 `candidates()` 作用域不可见，就按
   `appendSegmentCandidates()` 里的同名条件抄过来，不要自造常量。

   (d) 若构建或探针报 `ranked_` 与 `cache_` 长度不一致，先查是不是前置后 `rerank()`
   之前有读 `ranked_` 的地方；只许修这一处，不许顺手改排序逻辑。
4. 每改完一处就 `./scripts/build.sh`，构建过之后跑：
   `huixin-probe --cases tests/correction/cases.tsv`、`huixin-session-probe`、
   `huixin-replay` 三组（full / full `--holdout 0.2` / base）、`huixin-replay --report`、
   `huixin-replay --report-diff`。每跑完一组就把原始输出贴进文档，不许最后一起补。
5. `tests/correction/cases.tsv` 只追加：9 条目标做成 `repair` 行（目标不在候选 0 时用
   `contains` 注释），另补 3 条 4–6 字母缩写串；已有行一行不改。
6. `VERSION` 第三位 +1：`0.2.37` → `0.2.38`；开工时 main 若已更高，以当时实值 +1。
7. 若整组前置把 `top1_all` / `top3_all` 顶出门槛，允许改成「按切分串 / 宽松串自身
   libime 词分与候选表同尺度比较后插入」，但**不许退回一律接尾部**（已判死），
   改法写进文档第 1 节。

## 不许

- 不写 `/tmp` 或仓库外的一次性 C++ / Python 原型、不做落位模拟；一切数字只来自
  `./build/huixin-replay` 与 `./build/huixin-*-probe`。
- 不把采样 tsv、日志、临时文件提交进仓库。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/correction.{h,cpp}`、`src/pinyin_core.{h,cpp}`、`tests/correction/cases.tsv`、
  `VERSION`、`docs/verification/b55-r3.md`。
- 不碰 `src/huixin.cpp`、`tools/`、`data/`、`CMakeLists.txt`、`assets/`。
- 不改排序权重、bigram、词库、学习与 undo 语义、双拼、标点、UI。
- 不针对评测集：不把具体键值、具体词写进任何表或 `if (keys == "...")` 分支。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `src/pinyin_core.cpp` 的 `frontLoad` 落位改动（第 3 轮前必须存在）。
- `tests/correction/cases.tsv` 追加行。
- `docs/verification/b55-r3.md`，`## 3. 原始输出` 必须齐全（PR 正文自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-probe --cases tests/correction/cases.tsv` 末行 `total=`；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 末行 `total=`；
  - `./build/huixin-replay` 的 full / full `--holdout 0.2` / base 三行 `commits=` 与三行 `events=`；
  - `--report` 里 9 条目标的 `keys/text/full_rank` 行；
  - `--report-diff <main 侧 tsv> <本轮 tsv>` 的完整输出（main 侧 tsv 在取 r4 文件前采）；
  - 缩写串（2–6 字母、`abbrevIndex_` 命中）两侧 `full_rank` 对照表；
  - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 末行；
  - `./build/huixin-settings --selftest` 末行 `total=`（不许低于 45）；
  - `./scripts/build.sh --deb` 的包名一行 + `./scripts/check-deb.sh` 末行。
- `## 4. 结论` 逐条核对下表，实测列必须与 §3 数字一致。

  | 指标 | 要求 |
  |---|---|
  | full `miss` | ≤ 14 |
  | full `miss_parse` | ≤ 5 |
  | full `top1`（commits） | ≥ 0.967 |
  | full `top3`（commits） | ≥ 0.995（绝对命中 ≥ 2810） |
  | full `top1_all`（events） | ≥ 0.969 |
  | full `top3_all`（events） | ≥ 0.990 |
  | `--report-diff` | `moved_out_of_top3=0`；只出现无效串的键 |
  | 9 条目标 | 全部离开 `-1`；≥3 条进前 3 |
  | `smde → 什么的` | 允许掉名次，写清新名次 |
  | 缩写串候选顺序 | 与 main 逐条相同 |
  | `huixin-probe --cases` | `fail=0` |
  | session-probe | 35/35 |
  | p99 | ≤ 8 ms |
  | `settings --selftest` | ≥ 45 |
  | `check-deb.sh` | 全过 |

## 预算

最多 14 轮，构建最多 3 次。第 1 轮五个文件落地并构建；第 2 轮文档骨架；
**第 3 轮 `frontLoad` 必须进代码**；第 8 轮前跑完三组 replay 并把数字贴进文档；
到预算没做到就交判死说明与本轮实测数字（文档必须完整），不硬撑。
