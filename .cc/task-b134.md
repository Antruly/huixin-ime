# 任务：简拼同键按「词频/字母数」归一排序——`zg` 首条改「这个」（b134，Refs #721，closes: no）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#721` 是产品规则「简拼候选按 词频^α / 拼音长度^β 归一」的落地单。前两轮判退：

- `task-b124.md`（PR #722）：根因写错——去改 `abbrevIndex_` 表内排序，而 `zg` 前面几十条来自 libime 缩写解码、早已是语言模型序，缩写表只补尾部 128 条。
- `task-b134.md` 第一版：验收期望把汉字数当字母数（`主管` 7 字母按 4 算），基线又取自本机学习数据（`sm` 首条被 `sm 署名 0.1500 … suppress` 顶成「署名」），做出来必然判不过。本文是修正版。

本单把注入点放在**简拼解码段**，所有数字与期望都在干净数据根上实测，不做特判。

**本单 `closes: no`，只留 `Refs #721`。** `#721` 正文还押了一条非回归锚点「`sj` 首条仍是『时间』」，它与「`zg` 首条改『这个』」在纯幂律下互斥：按真实字母数，`这个(5字母) > 中国(8)` 要 β > 0.2439，`时间(7) > 设计(5)` 要 β < 0.1295，区间无交集。所以按本单落完，`sj` 首条会变「设计」、`时间` 到第 3——这是规则本身的结果，**关 `#721` 得等人先定口径**（issue `#721` 评论里列了三条候选：丢 `sj` 锚点 / 放弃 `zg` 锚点 / 换公式结构）。本单只负责把实现与证据做齐，不替人拍这条。

## 已核实事实

- 口径：`origin/main = a8a6484`，`VERSION = 0.3.36`，在 worktree 里 `./scripts/build.sh` 干净构建。
- **探针必须用干净数据根**：`XDG_DATA_HOME=<空目录> ./build/huixin-probe …`。默认数据根会读 `~/.local/share/huixin/learning/weights.tsv`（本机 2074 行），把 `sm` 首条顶成「署名」、条数从 149 抬到 150；CI 与干净机没有这份数据，用默认口径写死的期望复现不了。
- 干净口径基线（`--keys <串> | head -4`，`correction=false`、`rule=-`，即非切分组）：

  ```text
  zg:  0 中国   1 这个   2 资格   3 主管
  sm:  0 什么   1 生命   2 说明   3 上面
  sj:  0 时间   1 世界   2 设计   3 数据
  ```

  三条串候选条数都是 149（`| wc -l`）。三条都是 2 键、都以辅音字母开头，`Corrector::isValidPinyin` 为假。
- 词频取数函数已存在、无需新写：`huixin::languageModelFrequency(const libime::PinyinIME &, std::string_view)`（`src/core/smartset.cpp:137-150`，内部 `ime.model()->singleWordScore()`，按 `kFrequencyLow=-8.0` / `kFrequencyHigh=-2.0` 线性映射到 0–1，常数在 `src/core/smartset.cpp:29-30`）。
- `zg` 解码段前 12 条实测（`freq` = 归一化词频，`字母` = 拼音字母数，`value` = `freq / 字母^0.3`）：

  | idx | 词 | freq | 字母 | value |
  |---|---|---|---|---|
  | 0 | 中国 | 0.86019 | 8 | 0.46097 |
  | 1 | 这个 | 0.76705 | 5 | 0.47330 |
  | 2 | 资格 | 0.64666 | 4 | 0.42664 |
  | 3 | 主管 | 0.63941 | 7 | 0.35666 |
  | 4 | 中共 | 0.63232 | 9 | 0.32709 |
  | 5 | 最高 | 0.62886 | 6 | 0.36737 |
  | 6 | 职工 | 0.62571 | 7 | 0.34901 |
  | 7 | 足够 | 0.62549 | 5 | 0.38595 |
  | 8 | 整个 | 0.61230 | 7 | 0.34153 |
  | 9 | 照顾 | 0.60649 | 6 | 0.35431 |
  | 10 | 子宫 | 0.57944 | 6 | 0.33850 |
  | 11 | 祖国 | 0.57640 | 5 | 0.35566 |

  按 `value` 稳定降序、只看 ≥2 汉字的候选，前 8 是 `这个 / 中国 / 资格 / 足够 / 最高 / 主管 / 祖国 / 照顾`，`中共` 落到第 11。**这就是 β = 0.3 的验收期望**，不要照着 `#721` 正文里那张「这个/中国/资格/主管/中共/最高」的表来凑（那张是按汉字数当字母数得出的）。
- 单字候选在解码段尾部：`zg` 第 16–19 条是 `在 .7105 / 这 .6652 / 中 .5660 / 种 .5393`，`sm`、`sj` 的也是 `是 / 上 / 说 / 时`。公式不区分字数，整体重排会把这些单字顶到所有多字词前面（`zg` 首条变「在」，比现状更差），所以**单字候选不参与重排，保持原索引**。
- `sm` 重排后前 6 不变：`什么 .47378 / 生命 .36945 / 说明 .36797 / 市民 .35394 / 神秘 .35306 / 数码 .34667`（`什么` 本来就是最高）。
- `sj` 重排后会变：`设计 .48700 / 世界 .46163 / 时间 .45985 / 数据 .45828 / 实际 .42987 / 手机 .41861`，首条从「时间」变「设计」，`时间` 到第 3。这是规则本身的结果，不是 bug：保住 `时间 > 设计` 要 β < 0.13，而 `这个 > 中国` 要 β > 0.24，两个条件没有交集。**不许为这条写特判**，照实落进文档与结论。
- 缩写表的位置与边界：`hasSystemAbbrev` 定义在 `src/core/pinyin_core.cpp:1343`（声明 `src/core/pinyin_core.h:83`），调用点在 `:2645 / :2686 / :2776 / :2790 / :3222 / :3472`；学习词形前置在 `:3118`；尾部补档在 `:3721`，上限 `kMaxAbbrevSupplements = 128`（`:329`）。这三处都**不是** `zg` 前几条的来源，本单不改它们。
- 主串解码入口：`src/core/pinyin_core.cpp:2877` `decodeInto(keys_, false, "", decoded, nullptr, false);`（第三个参数是 rule 名，`requireSyllables=false`，所以 `zg` 这类串能解出候选）；`decodeInto` 定义在 `:1977`，候选次序就是解码器的语言模型序，未做任何长度归一。
- 排序器 `PinyinSession::rerank()` 在 `:4196`，重打置顶/撤销抑制/上下文都在里面；本单的重排必须发生在它之前。
- 24 键全拼基线本单不比绝对值，只比**同一棵树的前后**（`md5sum` 逐条相同即可）：
  `nihao women jintian gongzuo xiexie shijian zhongguo panduan huixin shurufa beijing tongxue kaifa
  wancheng xiangmu diaoshi ruanjian ceshi wangluo xitong anquan sudu tishi wenzhang`。

## 要做

1. **先复现分数**：写一段临时探针逻辑（或直接在 `tools/probe.cpp` 加一个只在本地用的临时打印，收尾前撤掉），把 `zg` 前 12 个候选的 `singleWordScore` / 归一化值 / 字母数 / `归一化值 / 字母数^0.3` 逐条打出来，与上表对照。**数字与上表不同就照实测走**，把实测表贴进文档并重新写期望；相同就沿用 β = 0.3。
2. **落重排**：在 `core/pinyin_core.cpp` 里，对本次「简拼键」解码输出的 **≥2 汉字的候选子序列** 做一次 `std::stable_sort`。判定条件三条同时成立：`hasSystemAbbrev(abbrevIndex_, keys_)` 为真、`Corrector::isValidPinyin(keys_)` 为假、键长 2–6 且不含 `kKeySeparator`。
   - 键值 = `归一化词频 / pow(字母数, β)`，β = 0.3；字母数取候选文本的拼音字母数（用已有的读音入口 `wordIndex()` / `charPinyin()`，不按汉字个数估）。
   - 分数相同保持原次序（`std::stable_sort`）。
   - `languageModelFrequency` 返回 0 或取不到读音的候选算「无分」，一律排在所有有分候选之后，且不许因此被挤出候选表。
   - **单字候选（1 个汉字）不参与重排，停在原索引。**
   - 只动这次解码输出的次序，不新建、不删除候选，条数不变。
3. **不动别的通道**：学习词形前置（`:3118`）、尾部补档（`:3721`）、`rerank()`（`:4196`）的相对次序逻辑一律不改；重排只作用于「系统缩写解码」这一段，且在 `rerank()` 之前完成，`originIndex_` 与 `ranked_` 的对齐关系必须照旧成立（改完自查两处 `push_back` 是否仍一一对应）。
4. **VERSION**：开工时 `cat VERSION` 现读，第三位 +1（本单落单时是 `0.3.36`；main 已被别的单抬过就按现读值 +1，不要照抄这个数）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/core/smartset.cpp` 的 `kFrequencyLow` / `kFrequencyHigh`；不改 `data/`；不改标点、金额、混输、学习、短语任何模块。
- **不许为个别词加特例表或白名单**（写死「zg→这个」之类）；不许为了把 `zg` 前 6 凑成某张手写列表、或为了让 `sj` 首条仍是「时间」去调 β。
- 不改 `abbrevIndex_` 的表内排序（第二轮就是这样判退的）。
- 不许把单字候选提前，也不许把「无分」候选排到有分候选前面。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 不关 issue：本单 `closes: no`，提交正文只写 `Refs #721`；`#721` 要等人定口径后另行关闭。

## 交付物

- `src/core/pinyin_core.cpp` 的重排实现（必要时 `src/core/pinyin_core.h` 加私有辅助函数）。
- `VERSION` 第三位 +1。
- `docs/verification/b134.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节），至少含：
  - 复现表：`zg` 前 12 条的 `singleWordScore` / 归一化 / 字母数 / 归一分值（原始行）；
  - 干净数据根（`XDG_DATA_HOME=<空目录>`）下 `--keys zg`、`--keys sm`、`--keys sj` 改动后的**前 6 条**（带 `correction=`、`rule=` 两列）与三条串的条数；
  - 本机默认数据根（带学习数据）下同样三条，作为差异说明，不改判定；
  - 24 键全拼基线的前后 `md5sum` 对照（每行 `键 md5前 md5后`，24 行全同）；
  - `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --report a.tsv` 与改后 `--report b.tsv` 的 `--report-diff a.tsv b.tsv` 的 `better/worse/same`（`worse` 必须 0），以及 `--holdout 0.2` 的 `commits=/top1=/top3=` 两行；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 的 `total=/pass=` 行（应 38/38）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对：`zg` 前 6 是否 = `这个/中国/资格/足够/最高/主管`；`sm` 前 6 是否不变；`sj` 首条变成什么（预期 `设计`，`时间` 第 3）并写清这是规则结果、不是特判；`worse` 是否为 0；24 键是否全同；三条串条数是否仍是 149。
- `## 4. 结论` 末尾必须有一行原话：`sj 首条 = 设计、时间 第 3：规则结果，关 #721 需人先定口径（本单 Refs，未关）`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 4 次。第 10 分钟前建 `docs/verification/b134.md` 骨架（节标题 + 口径写满），第 8 次 Bash 之前必须已经改过 `src/core/pinyin_core.cpp`；到预算没做完就停，把现状写进文档，不硬撑。
