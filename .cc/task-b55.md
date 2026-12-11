# 任务：解析类召回落位——切分串当首选通道（task-b55，Refs #183）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b42 第 4 轮做出了容错切分（分支 `origin/task/task-b42-r4-1211050657`，`b36599d`）：
`miss_parse` 9→3，合法串与事件分母指标一条没掉。但所有切分候选一律 `push_back`
到候选表尾部，救回的整句落在第 21 名以后，用户翻四页也看不见（第 5 轮按句分除以字数
重排、第 6 轮整句落位都已判死，见 `docs/verification/b42-r6.md`）。

问题不在算分，在**落位**：对严格切分不过的串，原串自己的候选本来就是逐字碎片
（`s'm'de`），把切分串排在它们后面没有道理。本单把切分串改成这类串的**主解码**，
原串碎片退到后面。合法串路径一条不改。

## 已核实事实

- 当前 `origin/main` 为 `79ec736`，`VERSION` = `0.2.36`（开工时以当时 main 现值为准）。本单只动第三位。
- 开工实测（2026-12-11 11:47，上述 main，`--weights-dir build/m9-weights`）：

  ```text
  full:    commits=2818 top1=0.975 top3=0.996 miss=18 miss_parse=9 miss_dict=9
  full:    events=2836 top1_all=0.969 top3_all=0.990
  holdout: commits=547  top1=0.876 top3=0.962 miss=14 miss_parse=12
  holdout: events=561  top1_all=0.854 top3_all=0.938
  base:    commits=2744 top1=0.772 top3=0.948 miss=92
  ```

  探针基线：`huixin-session-probe` 35/35、`huixin-probe --cases` 20/20、
  `huixin-perf-probe` p99=2.54ms、`huixin-settings --selftest` 45/45。
- 10 条目标的 `full_rank` 在 main 上：`smde→说明的`、`duoguimk→多轨模块`、
  `gogntogn→个哦概念图哦功能`、`fangjlai→放假来`、`fabyu→发布于`、
  `jaingquang→景区昂`、`sigjiao→四个角`、`doujais→都就爱上`、`dygwei→第一个为`
  全部为 `-1`（未定位）。同串的 `smde→什么的` 目前 `full_rank=0`，改落位时
  不许把它挤掉（绝对命中数只许不减）。
- 落位相关代码（文件行号以 `79ec736` 为准）：
  - `src/pinyin_core.cpp:981` `PinyinSession::candidates()`；`:925` `decodeInto()`
    的 `requireSyllables`（不合法串直接返回）；`:1141` 附近把裸串垫在最后；
    `:51` `kMaxCandidates=20`、`:56` `kMaxTotalCandidates=30`。
  - 缩写补档在 `:1281` 起，命中条件 `kMinAbbrevKeys=2` / `kMaxAbbrevKeys=6`
    （`:216`、`:217`），查 `abbrevIndex_->find(keys_)`。**4–6 个字母的缩写串
    与本单的切分串长度重叠**，必须区分开。
- b42-r4 分支已写好可复用的部分：`Corrector::segments(keys, limit)`
  （`src/correction.cpp`，编辑代价切分，替换只认邻键，整串最多 4 处编辑）、
  `decodeInto(..., perVariant)`、`decodeWide()`、`appendSegmentCandidates()`。
  merge-base 为 `bb2effa`，此後 `src/correction.*`、`src/pinyin_core.*`、
  `tests/correction/cases.tsv`、`CMakeLists.txt` 在 main 上零提交，可以直接取。
  但 r4 的**落位语义（接尾部）不要照抄**。
- `huixin-replay --report <tsv>` 输出列：`keys pinyin text logged_rank base_rank
  session_rank full_rank events top1_all top3_all mrr_all`；`--report-diff a.tsv b.tsv`
  逐行列出名次变化，是本单证明「合法串没动」的指定工具（不许用 `paste` 人工数）。

## 要做

1. 从 `origin/task/task-b42-r4-1211050657` 取 `segments()` 与 `decodeWide()`，
   落到当前 main（`src/correction.{h,cpp}`、`src/pinyin_core.{h,cpp}`）。
2. 改落位：`decodeKeys` 严格切分不过、且 `abbrevIndex_` 里查不到 `keys_` 时，
   把编辑数最少的切法（其次按 libime 分）当成**主解码**，解出的候选放在 `cache_`
   前部；逐字碎片、宽 n-best、裸串照旧接在后面。原来「原串候选先、切分候选后」
   的顺序对这类串反过来。
   - 缩写串（`abbrevIndex_` 命中，长度 2–6）**顺序必须与今天逐条相同**；
     切分不得插到它们前面。
   - 每个无效串取切分候选最多 20 条（要能覆盖目标），切法之间仍按 r4 的
     轮转合并，不许让最省的那一种吃光名额。
3. 合法串（`Corrector::isValidPinyin(decodeKeys)` 为真）一个字节都不许变：
   候选顺序、纠错标记、`base_`/`ranked_` 对齐关系全部照旧。
4. `tests/correction/cases.tsv` 只追加：把上面 10 条做成 `repair` 行（目标必须在
   候选里，允许不是候选 0 时用 `contains` 注释说明），已有行一行不改；
   另补 3 条 4–6 字母缩写串（如 `bjdx` 一类，从现有简拼用例里挑）保证缩写顺序不变。
5. 若「前置」导致 `top1_all`/`top3_all` 掉出验收下限，允许改成按「切分串自身
   libime 词分与候选表同尺度比较后插入」，但**不许回退到一律接尾部**（已判死），
   且同样要满足下列全部指标。改法写进验收文档第 1 节。
6. `VERSION` 第三位 +1，**基数取开工时 `origin/main` 的实际值**（不要照抄本文里的
   0.2.36——b54 若先落地，main 已是 0.2.37，本单应为 0.2.38）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/correction.{h,cpp}`、`src/pinyin_core.{h,cpp}`、
  `tests/correction/cases.tsv`、`VERSION`、`docs/verification/b55.md`。
- 不碰 `src/huixin.cpp`、`tools/`、`data/`、`assets/`、`CMakeLists.txt`。
- 不改排序权重、bigram、词库、学习与 undo 语义、双拼、标点、UI。
- 不许针对评测集：不把具体键值、具体词写进任何表或 `if (keys == "...")` 分支；
  唯一允许的输入是切分算法与落位规则本身。
- 不许用仓库外的一次性脚本产出验收数字；只许用 `./build/*` 探针与 replay。
- 文字、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/correction.{h,cpp}`：`Segment` 规则与 `segments()`。
- `src/pinyin_core.{h,cpp}`：主解码落位、名额参数、`decodesTarget()` 与候选列表同口径。
- `tests/correction/cases.tsv` 追加行。
- `docs/verification/b55.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-probe --cases tests/correction/cases.tsv` 末行 `total=`；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 末行 `total=`；
  - `./build/huixin-replay` 的 full / full `--holdout 0.2` / base 三行 `commits=` 与
    三行 `events=`；
  - `./build/huixin-replay --report b55.tsv` 里 10 条目标的 `keys/text/full_rank` 行；
  - `./build/huixin-replay --report-diff r-main.tsv b55.tsv` 的完整输出（`r-main.tsv`
    在开工 main 上采，随文档给出采样命令）；
  - 缩写串（2–6 字母、`abbrevIndex_` 命中）在 `r-main.tsv` 与 `b55.tsv` 的
    `full_rank` 对照表；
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

最多 20 轮，构建最多 3 次。第 6 轮前 `segments()` 与主解码落位要能编译；
第 12 轮前 6 条目标 `full_rank ≤ 2`；到预算没做到就交判死说明与本轮实测数字，不硬撑。
