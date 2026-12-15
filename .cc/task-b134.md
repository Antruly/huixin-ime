# 任务：简拼同键按「词频/字母数」归一排序——`zg` 首条改「这个」（b134，Closes #721）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#721` 是产品规则「简拼候选按 词频^α / 拼音长度^β 归一」的落地单。上一轮（`task-b124.md`，PR #722）
判退：根因写成「系统词库 `prob` 恒 0 → 同键退化 UTF-8 文本序」，于是改的是 `abbrevIndex_` 表内排序，
而 `zg` 的前二十条根本不由那张表产生——它来自 libime 缩写解码，已经按语言模型分排好，缩写表只补尾部。
本轮按 `#721` 正文里已实测的口径重做：用现成的 `languageModelFrequency()` 取模型分，按字母数做长度归一，
注入点放在**简拼解码段**，不碰 `abbrevIndex_` 的表内排序。

## 已核实事实

- 口径：`origin/main = 8da9bc3`，`VERSION = 0.3.36`，干净构建 `./scripts/build.sh`。
- 裸探针现状（本单落单前实测，`correction=false`、`rule=-`，即非切分组）：

  ```text
  $ ./build/huixin-probe --keys zg | head -4
  0	中国	correction=false	rule=-	source=zg
  1	这个	correction=false	rule=-	source=zg
  2	资格	correction=false	rule=-	source=zg
  3	主管	correction=false	rule=-	source=zg

  $ ./build/huixin-probe --keys sm | head -4
  0	署名	correction=false	rule=-	source=sm
  1	什么	correction=false	rule=-	source=sm
  2	生命	correction=false	rule=-	source=sm
  3	说明	correction=false	rule=-	source=sm

  $ ./build/huixin-probe --keys sj | head -4
  0	收集	correction=false	rule=-	source=sj
  1	时间	correction=false	rule=-	source=sj
  2	世界	correction=false	rule=-	source=sj
  3	设计	correction=false	rule=-	source=sj
  ```

- 候选表规模（同一次实测，`--keys <串> | wc -l`）：`zg` 149 条、`sm` 150 条、`sj` 150 条。三条串都是 2 键、
  都以辅音字母开头，`Corrector::isValidPinyin("zg")` 为假。
- 词频取数函数已存在、无需新写：`huixin::languageModelFrequency(const libime::PinyinIME&, std::string_view)`
  （`src/core/smartset.cpp:137-152`，内部 `model->singleWordScore()`，按 `kFrequencyLow=-8.0` /
  `kFrequencyHigh=-2.0` 线性映射到 0–1，常数在 `src/core/smartset.cpp:29-30`）。
- 主串解码入口：`src/core/pinyin_core.cpp:2877` `decodeInto(keys_, false, "", decoded, nullptr, false);`
  （第三个参数是 rule 名，`requireSyllables=false`，所以 `zg` 这类串能解出候选）；`decodeInto` 定义在
  `:1977`，候选次序就是 `scratch_->candidates()` 的语言模型序，未做任何长度归一。
- 缩写表的位置与边界：`explainAbbrev`/`abbrevIndex_` 命中判定用 `hasSystemAbbrev(abbrevIndex_, keys)`
  （`src/core/pinyin_core.cpp:1459` 附近）；学习词形前置在 `:3118`；尾部补档在 `:3721-3745`，
  上限 `kMaxAbbrevSupplements = 128`（`:329`）。这三处都**不是** `zg` 前几条的来源，本单不改它们。
- 排序器 `PinyinSession::rerank()` 在 `:4196`，重打置顶/撤销抑制/上下文都在里面；本单的重排必须发生在它之前。
- `#721` 正文已解出的约束（β 为长度归一指数）：`这个 > 中国` 要求 β > 0.2438，`这个 > 资格` 要求 β < 0.7651，
  `中国` 仍在第 3 名内要求 β < 约 0.42；**β = 0.3** 在区间内，期望次序是
  `这个 / 中国 / 资格 / 主管 / 中共 / 最高`。`sm`、`sj` 两侧字数相同（2 字母），长度归一不改它们的相对次序。
- 24 键全拼基线本单不比绝对值，只比**同一棵树的前后**（`md5sum` 逐条相同即可）：
  `nihao women jintian gongzuo xiexie shijian zhongguo panduan huixin shurufa beijing tongxue kaifa
  wancheng xiangmu diaoshi ruanjian ceshi wangluo xitong anquan sudu tishi wenzhang`。

## 要做

1. **先复现分数**：写一段临时探针逻辑（或直接在 `tools/probe.cpp` 加一个只在本地用的临时打印，收尾前撤掉），
   把 `zg` 前 12 个候选的 `singleWordScore`、归一化值、字母数、`归一化值 / 字母数^0.3` 逐条打出来，
   与 `#721` 表格里的六条对照。**数字与表格不同就照实测走**，并把实测表贴进文档、重新解 β 区间；
   相同就沿用 β = 0.3。
2. **落重排**：在 `core/pinyin_core.cpp` 里，对「简拼键」的解码结果做一次稳定重排。判定条件三条同时成立：
   `hasSystemAbbrev(abbrevIndex_, keys_)` 为真、`Corrector::isValidPinyin(keys_)` 为假、
   键长 2–6 且不含分隔符。重排的键值 `归一化词频 / pow(字母数, β)`（字母数取候选文本的拼音字母数，
   用已有的读音入口取，不要按汉字个数估）；分数相同保持原次序（`std::stable_sort`）；
   **模型里查不到（`languageModelFrequency` 返回 0）的候选一律视为「无分」，不许被排到有分的候选前面**，
   也不许因为重排把它们从候选表里挤掉。只动这次解码输出的向量次序，不新建/不删除候选。
3. **不动别的通道**：学习词形前置（`:3118`）、尾部补档（`:3721`）、`rerank()`（`:4196`）的相对次序逻辑
   一律不改；重排只作用于「系统缩写解码」这一段，且在 `rerank()` 之前完成，`originIndex_` 与
   `ranked_` 的对齐关系必须照旧成立（改完自查一遍两处 `push_back` 是否仍一一对应）。
4. **VERSION**：开工时 `cat VERSION` 现读，第三位 +1（本单落单时是 `0.3.36`，照做应得 `0.3.37`；
   main 已被别的单抬过就按现读值 +1，不要照抄这个数）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/core/smartset.cpp` 的 `kFrequencyLow` / `kFrequencyHigh`；不改 `data/`；不改标点、金额、
  混输、学习、短语任何模块。
- **不许为个别词加特例表或白名单**（写死「zg→这个」之类）；不许为了让某个词第 0 去调 β 到区间外。
- 不改 `abbrevIndex_` 的表内排序（上一轮就是这样判退的）。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 不关 issue（`#721` 由代码 PR 合并时自动关，本单正文不写关闭关键字以外的说明）。

## 交付物

- `src/core/pinyin_core.cpp` 的重排实现（必要时 `src/core/pinyin_core.h` 加私有辅助函数）。
- `VERSION` 第三位 +1。
- `docs/verification/b134.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节），至少含：
  - 复现表：`zg` 前 12 条的 `singleWordScore` / 归一化 / 字母数 / 归一分值（原始行）；
  - `--keys zg`、`--keys sm`、`--keys sj` 改动后的**前 6 条**（带 `correction=`、`rule=` 两列）；
  - 三条串的候选条数（`| wc -l`，应仍是 149 / 150 / 150）；
  - 24 键全拼基线的前后 `md5sum` 对照（每行 `键 md5前 md5后`，24 行全同）；
  - `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --report a.tsv`
    与改后 `--report b.tsv` 的 `paste` 逐行比第 7 列，数 `better/worse/same`（`worse` 必须 0），
    以及 `--holdout 0.2` 的 `commits=/top1=/top3=` 两行；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 的 `total=/pass=` 行（应 38/38）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对：`zg` 前 6 条是否等于 `这个/中国/资格/主管/中共/最高`；`sm`、`sj` 的首条是什么、
  与 `#721` 期望（`什么`/`时间`）是否一致，**不一致就照实写清分数与字母数**，不得为凑期望改 β 或加特例；
  `worse` 是否为 0；24 键是否全同。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 4 次。第 10 分钟前建 `docs/verification/b134.md` 骨架（节标题 + 口径写满），
第 8 次 Bash 之前必须已经改过 `src/core/pinyin_core.cpp`；到预算没做完就停，把现状写进文档，不硬撑。
