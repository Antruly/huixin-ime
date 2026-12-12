# 任务：nearby 召回加前置条件——只让「解不出来」的串吃到编辑距离 1 通道（b85，Closes #496）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

上一轮（分支 `task/task-b82-1212183406` @ `edc54d0`，PR #520）把「编辑距离 1 的已学 pattern」并进了候选，
`located 41 → 71` 是真的，但**无条件插入**在 holdout 上纯退化：逐行 `better=0 / worse=19`，
前 3 名绝对条数 33 → 24，`avg_rank` 0.538 → 0.603。已按判据打回（PR 已关，分支保留）。
本单只做一件事：给这条通道加**前置条件**，让它在「本来解不出来」的串上生效，在「本来就排对了」的串上让位。

## 已核实事实

下面每条都是我在 `origin/main = 8e3e1a4`（`VERSION=0.2.53`）与本轮分支 `edc54d0` 上、
各自独立 worktree 全新构建后实跑的原始输出，开工先复跑核对。

- main holdout / full：

  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --mode full --holdout 0.2 --report main-hold.tsv | grep -E '^(rebuilt|commits)'
  rebuilt_weights=1049
  commits=559 top1=0.893 top3=0.950 mrr=0.925 avg_rank=0.538 miss=2
  $ awk -F'\t' 'NR>1{f=$7+0; if(f==0)a++; else if(f>=0&&f<=2)b++; else if(f<0)c++} END{print a,b,c}' main-hold.tsv
  512 33 3

  $ ./build/huixin-replay ... --mode full --report main-full.tsv \
      --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights | grep -E '^(commits|avg_rank)'
  commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.131 miss=2
  $ awk ... main-full.tsv
  2784 49 31
  ```

- 被否的分支 `edc54d0`（同一台机器、同一份夹具）：

  ```text
  holdout: commits=559 top1=0.893 top3=0.934 mrr=0.921 avg_rank=0.603 miss=2
           awk → 512 24 3 ；逐行 better=0 worse=19（全 588 行里 19 条变差、0 条变好）
  full   : commits=2834 top1=0.978 top3=0.995 avg_rank=0.132 miss=2   awk → 2784 48 31
  ```

- 该分支的审计数字（`--weights-dir` 接上后）：`located 41 → 71`、`savable_top3 18 → 43`；
  不接权重时 `41 / 18` 逐字不变。39 条里 30 条从 `-1` 变成 ≥0、25 条进前三；
  点名 4 条 `tub→图片`、`yguai→应该`、`henping→横屏`、`fangda→放大` 都已救回（名次 1 / 5 / 2 / 1）。
  **这些结论可原样复用，不要重跑判因。**
- 实现落点（`edc54d0` 上已存在，取法见 §要做 1）：
  - `GlobalLearner::nearbyTargets()`（`src/global_learner.{h,cpp}`，只读、按权重降序、去重、上限 8）；
  - `PinyinSession` 第二个查询钩子（`src/session_rank.h` + `src/pinyin_core.h`）；
  - 接入块在 `src/pinyin_core.cpp`「权重表里学过、这一轮 libime 没给出的目标，补进候选头部」那一段；
  - `tools/replay.cpp` 在 main 上**还没有**这条接线：`runRetypeAudit()` 不接任何学习钩子，审计模式下
    `--weights-dir` 只被解析、不使用（实测仍是 `located=41`）。要量这条通道，必须把 `edc54d0` 里那段
    只读接线一并带回（`openAuditLearner()`、`probeRetype(..., learner)`、`runSession()` 里的
    `setGlobalNearbyTargets`），**默认（不给 `--weights-dir`）的输出与数字必须逐字不变**。
- `VERSION` 基数开工时现读（`cat VERSION`，本单落笔时 `0.2.53`）。本单改 `src/`，**第三位 +1**。

## 要做

1. **取回实现**：`git show edc54d0:src/global_learner.cpp` 等逐文件取改动（不要 `git switch`、不要整支 merge，
   该分支基线落后 main 一个 docs 提交，会显示假删除）。只在取回的代码上加条件，不要重写。
   同一支里把 `tools/replay.cpp` 的只读接线也带回（范围见交付物），这是本轮唯一允许的 `tools/` 改动。
2. **加前置条件（只此一处）**：只有「本串本来就解不出来」时才用 nearby 通道进候选：
   - 判据用「当前候选表里没有任何整串吃完的合法候选」——即解码还没给出可接受结果（`--retype-unlocated`
     判 `rank=-1` 的那一类）；
   - 或者等价写法：本串的**精确 pattern 在权重表里没有条目**、且插入后不顶掉 main 上 `rank ≤3` 的事件；
   - 二选一，实现里写清是哪一种，并在文档 §2 说明为什么不会影响「本来就排对」的串。
3. **顺序不变**：第 1 条仍留解码原序；nearby 目标接在已有 `learned` 之后，仍走同一个 `seen` 去重与落位函数。
4. `VERSION` 第三位 +1（按开工 `cat VERSION` 实际值）。
5. `docs/verification/b85.md`，五节：`1 口径` / `2 改动点与不变量` / `3 原始输出` / `4 冷热与位移对照` / `5 结论`。

## 不许

- 不改 `Corrector`、`data/typos.tsv`、标点判定、翻页键、候选键位、`src/smartset.cpp`、`tests/` 既有期望值。
- 只许新增那几处只读接线；不改审计 / 回放的既有输出字段与默认数字、不改门槛、不剔分母、不放宽 `--holdout` 分割点。
- 不在 `keyEvent` 里加 IO / 网络 / 大分配；查询只在候选组装阶段跑。
- 不许只贴「调参选出来的那一档」；不许拿「分母稀释」解释 `worse`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `src/global_learner.{h,cpp}`、`src/pinyin_core.{h,cpp}`、`src/huixin.cpp`、`src/session_rank.h` 的最小改动
  （取回 `edc54d0` 的内容 + 本单的前置条件）。
- `tools/replay.cpp`：只带回 `edc54d0` 里的那段只读接线（`openAuditLearner()`、`probeRetype(..., learner)`、
  `--retype-audit` 主入口传参、`runSession()` 里的 `setGlobalNearbyTargets`）。不新增命令行选项；
  不给 `--weights-dir` 时输出与 main 逐字一致（`located=41`、`savable_top3=18`、退出码 0）。
- `VERSION` 第三位 +1。
- `docs/verification/b85.md`，`## 3. 原始输出` 至少包含（原始行，不许改写）：
  - 审计三行（不接权重，应与 main 的 `41 / 18` 逐字一致）+ 接 `--weights-dir` 的三行（含退出码）；
  - `--mode full --holdout 0.2` 的 `rebuilt_weights` 与 `commits` 行 + `awk` 数出的 `rank0 / <=2 / <0`；
  - `--mode full --weights-dir <主工作区>/build/m9-weights` 的 `commits` / `avg_rank` 行 + `awk` 数出的三档；
  - main 与分支两份 holdout tsv 的逐行对比（`better` / `worse` 必须给绝对条数）；
  - 点名 4 条的 `--keys <before>` 名次；`--cases tests/correction/cases.tsv` 与 session 用例的 `total=` 行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4` 是「冷（空 `XDG_DATA_HOME`）/ 热（真实数据根）」× 「37 条命中 / 未命中」对照表，写清哪些串因为前置条件不再进通道。
- **不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

墙钟 45 分钟，构建最多 3 次。

**第 10 分钟前先建 `docs/verification/b85.md` 骨架并抓 holdout/full 基线**，再动 `src/`；
第 25 分钟前取回 `edc54d0` 的实现并加完条件、`./scripts/build.sh` 通过；
第 40 分钟前四个门槛数字落盘。到第 40 分钟门槛还差，就把实测值与差值写进 §5 交判死文档。

## 验收（逐条给数字，缺一条就是没做完）

1. `--retype-audit --retype-unlocated --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights`：
   `located ≥ 55`（main 41、上轮 71）、`savable_top3 ≥ 25`（main 18、上轮 43）。
2. `--mode full --holdout 0.2`：`top3` **≥ 0.950**、`0 < rank <= 2` 的条数 **≥ 33**、`avg_rank ≤ 0.538`，
   逐行 `worse = 0`（这三项是对上轮打回的正面回应）。
3. `--mode full --weights-dir ...`：`rank0 ≥ 2784`、`avg_rank ≤ 0.131`，逐行 `worse = 0`。
4. 39 条里仍 **≥6 条**从 `rank=-1` 变成 `rank≥0` 且 **≥1 条进前三**；点名 4 条
   `tub→图片`、`yguai→应该`、`henping→横屏`、`fangda→放大` 的名次要逐条贴（回退也不许超出前 5）。
5. `--cases tests/correction/cases.tsv` = `total=34 pass=34 fail=0`；`huixin-session-probe --cases tests/session/cases.tsv` 全过。
6. `huixin-perf-probe --repeat 3`：先 `uptime` 确认 1 分钟负载 < 1.0；三次 p99 最大值 **≤ 8.00 ms**，贴每一行。
   负载降不到 1.0 就不要跑、不要贴忙机数字，直接在 §5 写明「无空闲窗口」并按预算停手
   （本机 `qemu-system-x86` 常驻，负载常在 4–9）。
