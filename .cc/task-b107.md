# 任务：冷启动 `jdie → 记得` 掉出候选表（回归），换位通道应当命中（b107，Refs #527）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#527` 在 0.3.10 核对时记过 `jdie → 记得 rank=1`；`0.3.21`（`origin/main` = `9c3287b`）实测，
`--keys jdie` 一共 46 条候选、`rule` 全是 `-`，「记得」一条都没有。中间 b99 / b103 / b105
几轮都改过纠错通道的入口与跳过条件，这条掉出去是回归，不是本来就解不出。

`jdie` 与 `jide` 是同一组字母换了相邻两位（`j|d|i|e` ↔ `j|i|d|e`），正是「相邻换位」通道该管的情形；
现在这条通道对四键串没有产出，只出了 `ji'die` 的整串解码候选。

## 已核实事实

- `origin/main` = `9c3287b`（`VERSION` 0.3.21）。冷启动数据根（不带学习权重）：
  `XDG_DATA_HOME=$(mktemp -d)`，二进制为 `./scripts/build.sh` 的产物。
- `./build/huixin-probe --keys jdie` 共 46 条，`rule` 全为 `-`：「记得」不在表内。
  前 8 条：

  ```text
  0 间谍  1 金蝶  2 急跌  3 交叠  4 蛱蝶  5 鹣鲽  6 戒牒  7 剧跌
  ```

- 对照组（同一冷数据根）：
  ```text
  $ ./build/huixin-probe --keys jide   → 0 记得（第 0 条，`correction=false`）
  $ ./build/huixin-probe --dict-lookup 记得 → word=记得 single=0 forms=1 pinyin=ji'de
  ```
  词库里词和拼音都在，缺的是「从 `jdie` 走到 `ji'de`」这一步。
- `#527` 其余六条在 `9c3287b` 冷启动实测均已命中，本轮不许退：

  ```text
  dianda  → 颠倒 rank=1
  tuan    → 图案 rank=3（rule=segment）
  suca    → 素材 rank=1（rule=insert）
  jiek    → 即可 rank=1（rule=swap，source=jike）
  laingji → 量级 rank=4（rule=swap，source=liangji）
  qunju   → 全局 rank=1（rule=insert）
  ```

  注意 `jiek` / `laingji` 已经走 `rule=swap`，说明换位通道本身是活的，问题只落在四键串
  或这条具体切分上。
- `src/core/correction.cpp` 里纠错候选的四个入口：换错字母约 783 行、漏打插字母约 797 行、
  相邻换位约 808–814 行（`editKind = 4`，`input[i]==input[i+1]` 时跳过），另一处换位在 1048 行。
  `editRank` 把 `edit=3`（少打）排最前、`edit=4`（换位）第三。具体被哪一处挡掉要实测确认，
  不要从这段文字里直接下结论。

## 要做

1. 先判因，写进 `docs/verification/b107.md` §1：`jdie` 为什么产不出 `jide`——是换位入口被长度/
   重复字符判据跳过，是 `probe()` 里对结果做了额外过滤，还是命中后又被排序压到 46 名以后。
   逐条给 `src/core/correction.cpp` / `src/core/pinyin_core.cpp` 的行号，别只写结论。
2. 只改一处入口，让冷启动下 `--keys jdie` 的前 10 条里出现「记得」。不许按串特判：
   代码里不出现 `jdie`、`jide`、`记得` 字面量，不加串表，不动 `weights.tsv`。
3. 每改一处就复跑 `--keys jdie` 与上面六条对照，原始输出进 §3.2；不许一次改五处再量。
4. 冷启动改前 / 改后各跑一次 `--miss-audit`（`dict=hit` 条数与 `nbest=-1` 条数）进 §3.1；
   full 与 `--holdout 0.2` 的 `--report-diff` 五段计数进 §3.3；21 组既有探针逐项
   `exit/total/pass/fail` 进 §3.4；`./scripts/build.sh` 与 `./scripts/build.sh --deb` 末尾进 §3.5。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `data/`、`assets/`、`tests/`；不动 `weights.tsv`、不改 `input-log.jsonl`。
- 不换数据根、不挑子集、不放宽任何既有判据。
- 不在 `/tmp` 的副本工程里做多组试验：副本里跑整窗容易被信号杀掉、判「未产出改动」。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/` 下的最小改动 + `VERSION` 第三位相对开工时 `origin/main` +1。
- `docs/verification/b107.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前 / 改后 `--miss-audit` 原始行；
  - `--keys jdie` 改前 / 改后各前 12 条，改后要标出「记得」第几名；
  - 六条对照（`dianda`/`tuan`/`suca`/`jiek`/`laingji`/`qunju`）改后首条与目标名次，逐项；
  - full 与 holdout 的 `--report-diff` 五段计数；
  - 21 组探针逐项 `exit/total/pass/fail`；
  - `./scripts/build.sh` 末尾 8 行、`--deb` 出包文件名与 sha256。
- `## 4. 结论` 逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 45 轮，构建最多 8 次。第 10 分钟前先建 `docs/verification/b107.md` 骨架
（节标题 + 口径写满），再动 `src/`；第 30 分钟前必须有第一条 `--keys jdie` 改后输出落地。
到预算还没达标，就在 §4 写清卡在哪一条门槛、为什么，不许留「待填」。

硬门槛：冷启动 `--keys jdie` 前 10 条含「记得」；六条对照名次不比上面记的差；
`jide` 第 0 条仍是「记得」；full 与 holdout 两侧 `moved_out_of_top3=0`、`moved=0`；
21 组探针 `total/pass` 与 `9c3287b` 逐项相同。
