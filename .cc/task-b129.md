# 任务：末段裸声母按整音节展开——`shiy` → 试用（B129，Closes #733）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#731` 的三条目标里 `bdin→绑定`、`wdin→稳定` 已由 b128 修好；剩下的 `shiy→试用` 缺口性质不同：
`shiy` 的 39 条候选里**没有**「试用」，而「试用」的读音是 `shi'yong`——末段是**裸声母 `y`**，要展开成
整音节 `yong`，需要补三个字母。b128 那条「末段差一个字母」的路径（只做单字母插入）够不到这里，
放宽名额常数也生成不出来。本单只做这一条新路径，不动别的回捞分支。

## 已核实事实

全部在本轮 `origin/main = c542aaf`（`VERSION = 0.3.35`）、新编 detached worktree、
默认数据根（`XDG_DATA_HOME` **未设置**，即 `~/.local/share/huixin`）上实测。

- `./build/huixin-probe --keys shiy` 共 39 条，前 6 条原始输出：
  ```text
  0	使用	correction=true	rule=-	source=shiy
  1	食欲	correction=true	rule=-	source=shiy
  2	是要	correction=true	rule=-	source=shiy
  3	是与	correction=true	rule=segment	source=shiy
  4	是一	correction=true	rule=-	source=shiy
  5	事业	correction=true	rule=-	source=shiy
  ```
  39 条里 `grep -c 试用` = 0。
- 词库和读音都在，只是没被生成：`--keys shiyong` 与 `--keys shi'yong` 都是 20/44 条，`试用` 都排第 5 名（0 基）。
  即 `shiyong` 一次解码就能拿到它，缺的是 `shiy` → `shiyong` 这条展开。
- 同族对照（本单一条都不许退化，改前名次）：
  ```text
  chul -> 处理 @2      bding -> 绑定 @5     wding -> 稳定 @0
  bdin -> 绑定 @2      wdin -> 稳定 @1
  ```
- 回捞入口：`src/core/pinyin_core.cpp:3133` 调 `missingKeyTargets(decodeKeys, results[0].score())`，
  函数体 `:2197`。非法串分支现在只认两种形态（`:2224-2234`）：
  - `Corrector::completesTruncatedSyllable(keys)`（末段差几个字母，如 `bdi`+`n`）；
  - `isBareInitialRepair(keys)`（`:2129`，首段裸声母 + 末段差半个音节，b128 加的那条）。
  `shiy` 走的是第一条：`startPos` 落在 `shi` 之后（`:2237-2242`），`prefixSyllables = 1`。
- 插入循环在 `:2275-2276`：`for (pos = startPos; pos <= keys.size(); ++pos) for (char c = 'a'..'z')`——
  **只插一个字母**。`shiy` 在 `pos=4` 处插一字母最多得到 `shiyou`（`shi`+`yo`），永远到不了 `shiyong`。
- 展开后要按整词收：`:2246-2261` 的 `dictHasWord(split)` 用 `ime_->dict()->matchWords()` 卡「词库里有没有这个词」，
  `:2344` 用 `splitFullPinyin(candidate, count, split)` 切读音，`count = prefixSyllables + 1`。
- 常数（`:160-172`，本单不许改）：`kMinMissingKeyKeys=3`、`kMissingKeyPosition=1`、
  `kMaxMissingKeyTargets=8`、`kPerMissingKeyCandidate=5`、`kMissingKeyLead=0.0`；`kMinSegmentKeys=4`（`:80`）。
- 改前 22 串基线（`--keys` 前三条，逐字照抄；改后除 `shiy` 行外必须一致）：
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
  注意：这里全是**默认数据根**口径。`XDG_DATA_HOME` 指到空目录会得到另一套数（`wrzs` 变 `污染指数` 首条），
  两边不要混着比。
- full 基线（同机同根，`--mode full --weights-dir ~/.local/share/huixin --report`）：
  `rows=2941 rank0=2556 <=2=2763 <0=37`。

## 要做

1. 在 `missingKeyTargets()` 的非法串分支里加**一条**新形态：最长合法前缀 + **末段单字母裸声母**
   （如 `shi` + `y`），把末段展开成**以该声母开头的整音节**（`y` → `ya/ye/yi/yo/you/yu/…`），
   拼成 `shi'ya`、`shi'yong` 这类完整读音再交给解码器。判定条件写死三条：
   - 前缀按 `Corrector::isValidPinyin` 合法，且末段恰好 1 个字母、在声母表内；
   - 展开后的整串 `Corrector::isValidPinyin` 为真；
   - 只取 `dictHasWord()` 为真的整词（`:2246` 现成函数，照用），逐字碎片不收。
2. 展开出来的目标走**原有**名额与插入口径：`kMaxMissingKeyTargets` / `kPerMissingKeyCandidate` /
   `kMissingKeyPosition` / `kMissingKeyLead` 一个都不许改，插入后由现有 `MissingGroup` 排序决定名次。
3. 保证 `shiy` 的原有 39 条候选相对顺序不变（新目标只能新增，不许把 `使用/食欲/是要` 顶下去），
   同族串 `chul/bding/wding/bdin/wdin` 名次不变。

## 不许

- 不改 `tools/`、`data/`、`assets/`、`.cc/`；只动 `src/core/pinyin_core.cpp`（必要时 `src/core/correction.*` 的只读辅助）。
- 不为凑名次去调上面列出的任何常数，也不加抑制、不删候选、不动学习权重。
- 不用 `/tmp` 下的临时脚本做分析；判据一律来自 `./build/*-probe` 的原始输出。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<user>/` 绝对路径（用 `~/`，输出里的家目录改写成 `~/`）。

## 交付物

- `src/core/pinyin_core.cpp` 的新形态实现；`VERSION` 第三位 +1（开工时 `cat VERSION` 现读，别抄本文档的数字）。
- `docs/verification/b129.md`，五节 `## 1. 口径` / `## 2. 改动` / `## 3. 原始输出` / `## 4. 结论` / `## 5. 遗留`：
  - §3 必须贴 `--keys shiy` 的**全文**（39+ 条，逐行照抄，不许截断成前几条）、`--keys shiyong` 与 `--keys shi'yong` 的 `试用` 名次行；
  - 22 行基线（不带开关的 `--keys` 前三条，逐行比改前，`shiy` 行照实写）；
  - 同族 5 条串（`chul/bding/wding/bdin/wdin`）改后的目标名次行；
  - 21 组探针汇总（`huixin-session-probe` / `smartset` / `punct` 等，任何一条红都要贴出来并说明）；
  - `--mode full --report` 的绝对条数（`rank0` 不得低于 2550，`<=2` 不得低于 2758）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 出包行、`./scripts/check-deb.sh` 汇总（≥35/35）。
- §4 逐条核对：① `shiy` 候选表里出现 `试用`，名次**≤3**；达不到就照实写名次并给出 `shiyong`/`shi'yong` 的对照，
  说明是插入位置还是解码顺序压着，**不许调常数硬凑**；② 22 行基线除 `shiy` 行外逐字不变；
  ③ 同族 5 条不退化；④ 构建与打包三行齐备。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 22 轮，构建最多 4 次。

**第 3 次 Bash 之前先写出 `docs/verification/b129.md` 骨架**（五节标题 + 口径写满），
第 6 次 Bash 之前必须已改过 `src/core/pinyin_core.cpp`。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。先读 `:2197-2300` 这段（`missingKeyTargets` 的非法串分支与插入循环），
照着已有两条形态的写法加第三条，不要先去翻 libime 头文件、也不要重写整条回捞路径。
