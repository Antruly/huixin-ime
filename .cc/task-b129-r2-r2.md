# 任务：末段裸声母展开落地——`shiy` 出「试用」且 p99 不退化（B129-r2-r2，Closes #733）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

同一条需求已经被判退两轮，本单是第三轮，只许改这一个缺口，不许再开设计讨论：

- PR #739（`80ceef5`）：功能成立（`--keys shiy` 40 条、`试用` 第 1 名），但 p99 从 9.37 涨到 12.01–12.53、
  `readingSeen` 形同 1 条、验收文档口径把负名次算进 `<=2`。
- PR #744（`9d7919d`）：**零功能改动**。`src/` 只把 `isBareInitialLead()` 的声母表抽成
  `isBareInitialLetter()` 的等价重构，`missingKeyTargets()` 里没有新增展开形态，
  `docs/verification/b129-r2.md` §2–§5 全是「（待填）」。150 次工具调用耗在读代码与反复跑探针上，
  一个候选都没多出来。

本轮的判据只有两条：`--keys shiy` 里真的出现 `试用`（名次 ≤3）；生成它的代价让 p95/p99 守在门槛内。
两条都达成的当轮才算有产出，只达成一条按打到哪算哪写清，不许用文档措辞糊过去。

## 已核实事实

审查在 `origin/main = ebf4abb`（`VERSION = 0.3.35`）的 detached worktree、默认数据根
（`XDG_DATA_HOME` **未设置**，即 `~/.local/share/huixin`）、自建 Release 构建上实测：

- `./build/huixin-probe --keys shiy` 39 条，`grep -c 试用` = 0，前 6 条：

  ```text
  0	使用	correction=true	rule=-	source=shiy
  1	食欲	correction=true	rule=-	source=shiy
  2	是要	correction=true	rule=-	source=shiy
  3	是与	correction=true	rule=segment	source=shiy
  4	是一	correction=true	rule=-	source=shiy
  5	事业	correction=true	rule=-	source=shiy
  ```

- `--keys shiyong` 与 `--keys shi'yong` 里 `试用` 都是名次 5（0 基）。即词库与读音都在，
  缺的只是 `shiy` → `shiyong` 这条展开。
- 同族 5 条改前名次：`chul → 处理 @2`、`bding → 必定 @0`、`wding → 稳定 @0`、`bdin → 芭蒂娜 @0`、
  `wdin → 乌迪内 @0`（`--keys` 首条见下表）。
- 22 串基线（`--keys` 前三条，逐字照抄；改后除 `shiy` 行外必须一字不差）：

  ```text
  nihao	你好,拟好,你
  shi	是,时,使
  yig	一个,一根,一共
  zg	中国,这个,资格
  sm	署名,什么,生命
  sj	收集,时间,世界
  yg	一股,一个,应该
  yigu	一股,一句,已故
  jian	见,件,间
  ji'an	吉安,积案,几案
  dinshi	但是,电视,胆识
  soudao	都到,都倒,窦道
  zuiyo	最有,最要,最优
  gdong	广东,股东,滚动
  lduang	路段个,路段,两段
  xxibidui	信息比对,信息,详细
  fangjlai	放进来,方剂来,防具来
  duoguimk	多股imk,多鬼门开,多规模可
  wrzs	无人值守,污染指数,我日杂
  wurzs	无人值守,污染指数,污染在
  chul	出来,畜力,处理
  shiy	使用,食欲,是要
  ```

- 回放基线：`--mode full --weights-dir ~/.local/share/huixin --report <tsv>` 后
  `--report-diff <tsv> <tsv>` = `rows=2941 a_top1=2556 a_top3=2763 a_miss=35`。
- 延迟基线（`--repeat 3`，3670 行日志）：`p50≈1.03 p95 6.01/6.03/6.01 p99 9.32/9.42/9.40`，
  `worst_p99=9.42`，`gate_ms=8.00`。门槛按「改动版不比未改动版高 0.3ms」= `p95 ≤ 6.35`、`p99 ≤ 9.70`。
- 为什么 `shiy` 现在补不出来：插入循环在 `src/core/pinyin_core.cpp:2275`（`for pos = startPos…
  for c = 'a'…'z'`）只插**一个**字母；`shiy` 的 `startPos=4`（最长合法前缀 `shi`），
  `prefixSyllables=1`，插一字母最多到 `shiyou`，够不到 `shiyong` 的三个字母。放宽
  `kMaxMissingKeyTargets` / `kPerMissingKeyCandidate` 无效，别再试。
- 现成零件（都在 `missingKeyTargets()` 里，函数体 `:2197-2400`）：
  `dictHasWord`（`:2248`，走 `ime_->dict()->matchWords()`，便宜）、
  `splitFullPinyin(candidate, count, split)`（`:2344`）、
  `decodeInto(candidate, …, kPerMissingKeyCandidate)`（`:2354`，贵，只该对过筛的串调）。
  首段裸声母那条形态（`:2285-2325`）用 `bareInitialSplit()` 逐候选取读法再用 `readingSeen` 去重的写法，
  就是本单 `readingSeen` 要照抄的模式。
- 音节枚举不用另造表：`src/core/correction.cpp:361` 已有
  `syllablesByFirst()`（`const std::unordered_map<char, std::vector<std::string>>&`，file-static），
  只差在 `src/core/correction.h` 里加一个 `static` 只读访问器把它公开（10 行内，允许）。`y` 开头的音节
  二十条上下，全过一遍 `isValidPinyin` + `dictHasWord` 也不贵，真正进 `decodeInto` 的只有有整词的那几条。

## 要做

按这个顺序做，前一条没验过不进下一条：

1. **先让 `试用` 出现**（功能面）。在 `missingKeyTargets()` 的非法串分支加第三条形态：
   最长合法前缀 + 末段单字母裸声母（`shi` + `y`）。
   - 前缀 `Corrector::isValidPinyin(prefix)` 为真，末段恰好 1 个字母且在该声母表内；
   - 对 `syllablesByFirst()[末段字母]` 里的每个音节 `s`：`candidate = prefix + s`，
     `Corrector::isValidPinyin(candidate)` 为真、`splitFullPinyin(candidate, syllableCount(prefix) + 1, split)`
     成功、`dictHasWord(split)` 为真，才 `decodeInto(...)`；
   - 收进现有 `MissingGroup`，按现有 `kMissingKeyLead` / `kMaxMissingKeyTargets` /
     `kPerMissingKeyCandidate` 口径落位，**常数一个不改**；
   - 自检命令：`./build/huixin-probe --keys shiy | grep -c 试用` 必须 ≥1，且 `试用` 名次 ≤3。
2. **再压成本**（性能面）。每个音节先 `dictHasWord` 再解码，顺序不许反；展开出去的解码只走一次，
   靠现有 `decodeCacheEntry(stripKeySeparators(keys))` 缓存，不许在每次候选生成里新建集合
   （PR #739 就是这么把 p99 顶到 12ms 的）；需要去重就用现成的 `tried`。
3. **修 `readingSeen`**：去重键用逐候选读法（照 `bareInitialSplit()` 分支的写法，或直接用
   `candidateFullPinyin(i)`），让 `kPerMissingKeyCandidate` 真能收满 5 条。若你决定「每个读法只收 1 条」，
   必须在 §2 写清语义并说明为什么留着这个循环，不许留一个永不生效的去重。
4. **文档**：`rank0` / `<=2` / `neg` 统一口径（负名次单列，不进 `<=2`）；`huixin-perf-probe` 两边原始输出
   必须进 `## 3. 原始输出`，p99 结论只在 §4 引用。

## 不许

- 不许拿等价重构充改动：`git diff --stat origin/main -- src/` 只有改名/抽函数/加注释这类改动，
  整轮判废（PR #744 就是这一条）。
- 不改 `tools/`、`data/`、`assets/`、`.cc/`。改动限 `src/core/pinyin_core.cpp`；
  `src/core/correction.h/.cpp` 只允许加 `syllablesByFirst()` 的只读访问器。
- 不为凑名次调 `kMinMissingKeyKeys / kMissingKeyPosition / kMaxMissingKeyTargets /
  kPerMissingKeyCandidate / kMissingKeyLead / kMinSegmentKeys`，不加抑制、不删候选、不动学习权重。
- 不把 p99 写成「既有问题」了事：未改动版与本单的数字必须并排放进文档。
- 不用 `/tmp` 下的临时脚本做分析；判据一律来自 `./build/*-probe` 与 `./build/huixin-replay` 的原始输出。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<user>/` 绝对路径（用 `~/`）。
- 验收文档里不许留「（待填）」。`scripts/check-delivery.sh` 现在会直接挡这一条，留着等于整轮白跑。

## 交付物

- `src/core/pinyin_core.cpp` 的展开形态（必要时加 `correction.h/.cpp` 的只读访问器）；`VERSION` 第三位 +1
  （开工时 `cat VERSION` 现读，别抄本文档的数字）。
- `docs/verification/b129-r2-r2.md`，五节 `## 1. 口径` / `## 2. 改动` / `## 3. 原始输出` /
  `## 4. 结论` / `## 5. 遗留`：
  - §2 写清展开形态的判定条件、`dictHasWord` 与 `decodeInto` 的调用次数（改前改后各多少次）、
    `readingSeen` 的键是什么；
  - §3 贴 `--keys shiy` 全文（40 条上下，逐行照抄，不许截断）、`shiyong` 与 `shi'yong` 的 `试用` 名次行、
    22 串基线、同族 5 条的 `--keys` 前三行、`--mode full --report` 后的 `--report-diff` 汇总、
    **`huixin-perf-probe --repeat 3` 两边各自的原始输出**、`build.sh` 末尾 8 行、`--deb` 出包行、
    `check-deb.sh` 汇总；
  - §4 逐条核对：① `试用` 名次 ≤3 且原 39 条相对顺序不变；② 22 串基线除 `shiy` 行逐字不变；
    ③ 同族 5 条不退化；④ `worst_p95 ≤ 6.35`、`worst_p99 ≤ 9.70`，并排出「未改动 / 本单 / 差值」三列；
    ⑤ `--report-diff` 的 `b_top3` 不低于 2763；
  - §5 只写确实没做完的。
- 收尾自检三条命令的原始输出（进 §3）：`grep -c 试用`、`grep -c 待填`（必须 0）、
  `git diff --stat origin/main -- src/`（必须非空）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 18 轮，构建最多 3 次。

- 第 2 次 Bash 之前：只读 `src/core/pinyin_core.cpp:2197-2400` 与 `:160-175` 常数区，不翻其他文件。
- 第 6 次 Bash 之前：`--keys shiy | grep -c 试用` 必须已经 ≥1；没到就继续改功能，不许转头研究性能。
- 第 10 次 Bash 之前：`huixin-perf-probe` 两边数字出来（含 `--repeat 3`）。
- 结束前：`grep -c 待填 docs/verification/b129-r2-r2.md` = 0，`git diff --stat origin/main -- src/` 非空。
