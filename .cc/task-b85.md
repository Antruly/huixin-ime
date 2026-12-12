# 任务：nearby 召回加前置条件——只让「解不出来」的串吃到编辑距离 1 通道（b85，Closes #496）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

上一轮（分支 `task/task-b82-1212183406` @ `edc54d0`，PR #520）把「编辑距离 1 的已学 pattern」并进了候选，
`located 41 → 71` 是真的，但**无条件插入**在 holdout 上纯退化：逐行 `better=0 / worse=19`，
前 3 名绝对条数 33 → 24，`avg_rank` 0.538 → 0.603。已按判据打回（PR 已关，分支保留）。
本单只做一件事：给这条通道加**前置条件**，让它在「本来解不出来」的串上生效，在「本来就排对了」的串上让位。

目录已分层（`#546`）：引擎核心在 `src/core/`，fcitx5 适配层在 `src/fcitx5/`。
本单动到的实现都在 `src/core/`，`huixin.cpp`（插件入口）在 `src/fcitx5/`。

## 上一轮实测（第 1 轮分支 `2076d81`，PR #535，已打回）

第 1 轮把两道门（「本串一条已学目标都没有」+「候选表里没有整串吃完的候选」）与「最多借 2 条」一起实现了，
代码读下来没错，但三道门叠起来等于恒关，审计路径上一次都没放行：

```text
$ ./build/huixin-replay --retype-audit --retype-unlocated --weights-dir build/m9-weights
retype_audit_savable audited=143 savable=41 savable_top3=18
retype_unlocated audited=143 located=41 invalid_keys=3 empty_decode=0 target_missing=99 other=0
```

`located` 与 main 逐字相同（41），点名 4 条全 `rank=-1`；唯一放开的那次把 holdout 的 `meii`
与 full 的 `shiu` 往外推（`worse=1`、`better=0`），`top3` 0.950 → 0.948、`<=2` 33 → 32、
`avg_rank` 0.538 → 0.544、full `avg_rank` 0.131 → 0.132。

原因：39 条里绝大多数「有精确 pattern、但目标文本不在候选表」的串，第 1 道门的
`globalTargets_(keys_)` 非空，直接被拦；剩下没精确目标的那些，第 2 道门在没接读音表时按
libime 句子的结束位置判「整串吃完」，也拦掉。两道门各拦一半，交集是空集。

**本轮先量再改，不许再叠一道「看着稳」的门了事。**

## 上一轮打回（第 2 轮分支 `4ca8afe`，PR #550，已关）

同一台机器、同一份夹具，审查侧独立 worktree 全新构建后实跑（`origin/main = df67a9c`，`VERSION=0.3.1`）。
代码方向对，门不再恒关，下列三条没做完，其余已到线、原样保留。

```text
retype_audit_savable audited=143 savable=50 savable_top3=26
retype_nearby_gate audited=140 exact_hit=34 decode_full=132 passed=106 blocked_total=34
retype_unlocated audited=143 located=50 invalid_keys=3 empty_decode=0 target_missing=90 other=0
retype bucket=redo before=tub    after=tup     of=53  keys=tup     text=图片 rank=-1
retype bucket=redo before=yguai  after=ygai    of=21  keys=ygai    text=应该 rank=-1
retype bucket=redo before=henping after=hengping of=86 keys=hengping text=横屏 rank=1
retype bucket=redo before=fanda  after=fangda  of=62  keys=fangda  text=放大 rank=1
```

1. `located=50`，离 55 差 5；点名 4 条只救回 2 条（`henping` 1、`fanda` 1），`tub→图片`、`yguai→应该`
   仍 `rank=-1`。文档 §2.2 写的「`tub` 修成 `tup` 后『图片』成立」与实跑不符——这两个正是被本轮
   `fits()` 判据挡在落位之前的。
2. `retype_nearby_gate audited=140` 与 `retype_audit_savable audited=143` 差 3（与 `invalid_keys=3`
   同数）。任务单要求「不许各门自己一套分母」，守衡检查只查了 `34+106=140`，没查与 143 的关系。
3. holdout / full 两份 `--report` 与 main 逐行 `moved=0`（`rows=588` / `rows=2941`，`a_top1==b_top1`、
   `a_top3==b_top3`）。审计路径救回的 9 条在会话路径上一条都没进候选：要么逐条说明是被哪道判据拦掉的，
   要么在 §5 写明「这一路在会话路径上恒关」，不许当成已生效交付。
4. `docs/verification/b85.md` 只有 §1、§2，没有 `## 3. 原始输出`、`## 4` 冷热与位移对照、`## 5 结论`，
   PR 正文「验证」因此是空的。
5. p99 三轮 8.76 / 8.99 / 9.05 ms，`worst_p99=9.05ms`；跑时 1 分钟负载 3.48，按任务单不作判据，
   但也拿不出 ≤8.00 的证据。

下一轮只补这五条：

- 让 `tub→图片`、`yguai→应该` 至少进前 5，`located ≥ 55`；点名 4 条逐条贴原行。
- `retype_nearby_gate` 的分母与 143 对齐，或写清差的那 3 条去哪了。
- 逐条列出被 `fits()` / 前置条件拦掉的借词与拦它的代码位置。
- 补全 §3 / §4 / §5，原始行不许改写。
- p99 等负载 < 1.0 再测；等不到就写「无空闲窗口」。

已到线、不要重跑：不接 `--weights-dir` 时 `41 / 18 / located=41` 逐字一致且不出 `retype_nearby_gate` 行；
holdout `top3=0.950` `<=2=33` `avg_rank=0.538`；full `rank0=2784` `avg_rank=0.131`；cases 34/34、
session 37/37；`VERSION` 只动第三位；`tools/replay.cpp` 只加只读接线。

## 上一轮打回（第 3 轮分支 `c4625bd`，PR #561，已关）

审查侧独立 worktree 全新构建后实跑（`origin/main = f2191b6`，`VERSION=0.3.1`）。分母修正已过，剩下这几条没做完：

```text
retype_audit_savable audited=143 savable=50 savable_top3=26
retype_nearby_gate audited=140 exact_hit=34 decode_full=132 passed=106 blocked_total=34 skipped=3 denominator=143
retype_unlocated audited=143 located=50 invalid_keys=3 empty_decode=0 target_missing=90 other=0
$ ./build/huixin-replay --report-diff main-hold.tsv hold.tsv  → rows=588  moved=0 moved_out_of_top3=0
$ ./build/huixin-replay --report-diff main-full.tsv full.tsv  → rows=2941 moved=0 moved_out_of_top3=0
$ ./build/huixin-probe --keys tup  → 0  图片
$ ./build/huixin-probe --keys ygai → 0  应该
```

1. `located=50 < 55`；`savable` / `located` 与前一轮逐字相同——本轮只动了 gate 分母与文档。
2. `tub→图片`、`yguai→应该` 仍 `rank=-1`（任务单要求至少进前 5）。两个目标在 `--keys` 侧都是第 0 条
   （`tup`→图片、`ygai`→应该），说明目标本身可解，卡在落位：`fits()`（`src/core/pinyin_core.cpp` 约 1960 行）
   要求目标键串能由当前按键拼出，而 `tub` / `yguai` 与 `tup` / `ygai` 差一个键，全被挡在插入之前。
3. 会话路径 `moved=0`：审计路径救回的 9 条在 holdout / full 上一次都没生效，按本单原文不算交付。
4. §3.4 用 `paste` 手工计数，违反 `docs/DEVELOPMENT-PROCESS.md` §4；名次位移一律用 `--report-diff`。

下一轮（最后一轮）只做一件事：**借词不再走 `fits()` 落位，直接接在候选头部。**

- `nearbyTargets()` 的结果过了现有门控之后，**不再**交给 `fits()` / decode 落位，直接走 `gather()` 进候选头部，
  仍用同一个 `seen` 去重、仍受 `kMaxNearbyLearned` 上限。候选表里出现与当前键串差一个键的目标是纠错候选的
  正常语义，不算违规。
- 插入前加一道可验证的条件，二选一，并在 §2 写清选哪个、为什么不会把上一版退化的 19 条再放进来：
  a) 用目标 pattern 自己的键串解一次，目标在该候选表前 3 才插入；
  b) 目标键串与当前键串编辑距离恰为 1，且该 pattern 在权重表里 `count ≥ 2`。
- 验收：`located ≥ 55`；点名 4 条 `tub→图片`、`yguai→应该`、`henping→横屏`、`fanda→放大` 至少进前 5；
  **holdout `better ≥ 1` 且 `worse = 0`**；full 同口径；两份 `--report-diff` 都要贴 `moved=` 行。
- 若注入后 holdout `worse > 0` 压不下去：停手，把逐条 `worse` 行、每道条件放行了谁、以及「nearby 通道与本
  holdout 口径冲突」的结论写进 §5 交判死。不要再叠门，不要跑第四轮。
- 预算：墙钟 45 分钟，构建 ≤3 次；第 15 分钟前 `--report-diff` 的 `moved=` 行必须落盘。
- 范围与 `## 不许` 不变（不动 `Corrector`、`data/typos.tsv`、`tests/` 期望值、翻页键、候选键位）。
- `VERSION` 第三位 +1，开工现读 `cat VERSION`。

## 已核实事实

下面每条都是我在 `origin/main = 8e3e1a4`（`VERSION=0.2.53`）与本轮分支 `edc54d0` 上、
各自独立 worktree 全新构建后实跑的原始输出，开工先复跑核对。
其中 `origin/main` 的 sha 与 `VERSION` 已随阶段推进作废，以开工时 `git log -1` 与 `cat VERSION` 为准。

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
  - `GlobalLearner::nearbyTargets()`（`src/core/global_learner.{h,cpp}`，只读、按权重降序、去重、上限 8）；
  - `PinyinSession` 第二个查询钩子（`src/core/session_rank.h` + `src/core/pinyin_core.h`）；
  - 接入块在 `src/core/pinyin_core.cpp`「权重表里学过、这一轮 libime 没给出的目标，补进候选头部」那一段；
  - `tools/replay.cpp` 在 main 上**还没有**这条接线：`runRetypeAudit()` 不接任何学习钩子，审计模式下
    `--weights-dir` 只被解析、不使用（实测仍是 `located=41`）。要量这条通道，必须把 `edc54d0` 里那段
    只读接线一并带回（`openAuditLearner()`、`probeRetype(..., learner)`、`runSession()` 里的
    `setGlobalNearbyTargets`），**默认（不给 `--weights-dir`）的输出与数字必须逐字不变**。
- `VERSION` 基数开工时现读（`cat VERSION`，`main` 在 0.3.0 发布后为 `0.3.0`，本单落 `0.3.1`）。
  **不要**沿用上一轮的 `0.2.54`——那是 0.3.0 发布前算的，会和 `main` 撞车。本单改 `src/`，**第三位 +1**。

## 要做

1. **取回实现**：`git show edc54d0:src/global_learner.cpp` 等逐文件取改动（历史路径是分层前的，
   取回后落到 `src/core/` 同名文件；不要 `git switch`、不要整支 merge，
   该分支基线落后 main 一个 docs 提交，会显示假删除）。只在取回的代码上加条件，不要重写。
   同一支里把 `tools/replay.cpp` 的只读接线也带回（范围见交付物），这是本轮唯一允许的 `tools/` 改动。
2. **先加计量，再加条件**：
   - 在 `--retype-audit` 的汇总里加一行 `retype_nearby_gate`，逐门计数：
     `exact_hit=<n>`（本串有精确 pattern 目标而被拦）、`decode_full=<n>`（当前候选表已有整串吃完的候选）、
     `passed=<n>`、`blocked_total=<n>`。39 条要能对上 `located=41` 的分母，不许各门自己一套分母。
   - 然后按计数选门，只留**能放行 ≥6 条**的那一道：
     a) 「本串的精确 pattern 在权重表里没有条目」（任务原给的第二种写法），或
     b) 「当前候选表里没有任何整串吃完的合法候选」，但判据必须与 `--retype-unlocated` 判 `rank=-1`
        的那条同源（同一函数、同一口径），不许像上一轮那样另写一套「句子结束位置」的近似；
   - 两种都试过就贴两种的 `passed` / `blocked_total` 计数，选放行多的那个；只留一道门，
     不许再把两道门叠在一起求交集（上一轮 `located` 原地不动的直接原因）。
   - 实现里写清用的是哪一种，并在文档 §2 说明为什么不会影响「本来就排对」的串。
3. **顺序不变**：第 1 条仍留解码原序；nearby 目标接在已有 `learned` 之后，仍走同一个 `seen` 去重与落位函数。
4. `VERSION` 第三位 +1（按开工 `cat VERSION` 实际值）。
5. `docs/verification/b85.md`，五节：`1 口径` / `2 改动点与不变量` / `3 原始输出` / `4 冷热与位移对照` / `5 结论`。
   §3 必须先贴 `retype_nearby_gate` 的逐门计数，再贴 §验收 的数字。

## 不许

- 不改 `Corrector`、`data/typos.tsv`、标点判定、翻页键、候选键位、`src/core/smartset.cpp`、`tests/` 既有期望值。
- 只许新增那几处只读接线；不改审计 / 回放的既有输出字段与默认数字、不改门槛、不剔分母、不放宽 `--holdout` 分割点。
- 不在 `keyEvent` 里加 IO / 网络 / 大分配；查询只在候选组装阶段跑。
- 不许只贴「调参选出来的那一档」；不许拿「分母稀释」解释 `worse`。
- 不许带与任务无关的文件：上一轮把落后的 `docs/verification/v0.2.53.md` 一起提交了，本轮只许动交付物列出的路径。
- 分支必须基于当时的 `origin/main`（`0.3.0` 之后），不许把别的任务分支一起带进来。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `src/core/global_learner.{h,cpp}`、`src/core/pinyin_core.{h,cpp}`、`src/fcitx5/huixin.cpp`、
  `src/core/session_rank.h` 的最小改动
  （取回 `edc54d0` 的内容 + 本单的前置条件）。
- `tools/replay.cpp`：只带回 `edc54d0` 里的那段只读接线（`openAuditLearner()`、`probeRetype(..., learner)`、
  `--retype-audit` 主入口传参、`runSession()` 里的 `setGlobalNearbyTargets`）。不新增命令行选项；
  不给 `--weights-dir` 时输出与 main 逐字一致（`located=41`、`savable_top3=18`、退出码 0）。
- `VERSION` 第三位 +1。
- `docs/verification/b85.md`，`## 3. 原始输出` 至少包含（原始行，不许改写）：
  - `retype_nearby_gate` 逐门计数（`exact_hit` / `decode_full` / `passed` / `blocked_total`）；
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
**第 20 分钟前 `retype_nearby_gate` 四种计数必须落盘**（先量后改，量不出来就不要动候选逻辑）；
第 30 分钟前选定唯一一道门、`./scripts/build.sh` 通过、`located` 至少 47；
第 40 分钟前四个门槛数字落盘。到第 40 分钟门槛还差，就把实测值与差值写进 §5 交判死文档。

## 验收（逐条给数字，缺一条就是没做完）

1. `--retype-audit --retype-unlocated --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights`：
   `located ≥ 55`（main 41、上轮 71）、`savable_top3 ≥ 25`（main 18、上轮 43）。
2. `--mode full --holdout 0.2`：`top3` **≥ 0.950**、`0 < rank <= 2` 的条数 **≥ 33**、`avg_rank ≤ 0.538`，
   逐行 `worse = 0` **且 `better ≥ 1`**（`better=0` 说明这条通道在会话路径上没生效，按未交付算；
   `--report-diff` 的 `moved=` 行必须贴）。
3. `--mode full --weights-dir ...`：`rank0 ≥ 2784`、`avg_rank ≤ 0.131`，逐行 `worse = 0`。
4. 39 条里仍 **≥6 条**从 `rank=-1` 变成 `rank≥0` 且 **≥1 条进前三**；点名 4 条
   `tub→图片`、`yguai→应该`、`henping→横屏`、`fangda→放大` 的名次要逐条贴（回退也不许超出前 5）。
5. `--cases tests/correction/cases.tsv` = `total=34 pass=34 fail=0`；`huixin-session-probe --cases tests/session/cases.tsv` 全过。
6. `huixin-perf-probe --repeat 3`：先 `uptime` 确认 1 分钟负载 < 1.0；三次 p99 最大值 **≤ 8.00 ms**，贴每一行。
   负载降不到 1.0 就不要跑、不要贴忙机数字，直接在 §5 写明「无空闲窗口」并按预算停手
   （本机 `qemu-system-x86` 常驻，负载常在 4–9）。

## 第 4 轮打回（判死）：借词直插在 holdout 上净退化（PR #565，分支 `fe9fb64`，已关）

审查侧独立 worktree 全新构建后实跑（`origin/main = d02f2cd`，`VERSION=0.3.1` → 分支 `0.3.2`）。

过的（逐字相同）：

```text
retype_audit_savable audited=143 savable=64 savable_top3=37
retype_nearby_gate audited=140 exact_hit=34 decode_full=132 passed=106 blocked_total=34 skipped=3 cond_reject=24 borrowed=140 denominator=143
retype_unlocated audited=143 located=64 invalid_keys=3 empty_decode=0 target_missing=76 other=0
（不接 --weights-dir）savable=41 savable_top3=18 / located=41 target_missing=99
total=34 pass=34 fail=0 ；total=37 pass=37 fail=0 ；check-deb 36/36
```

不过的：

```text
holdout: commits=559 top1=0.893 top3=0.936 avg_rank=0.658  awk → 512 25 3
full   : commits=2834 top1=0.978 top3=0.995 avg_rank=0.134 awk → 2784 48 31
```

1. 验收 2 三项全不过：`top3 0.936 < 0.950`、`0<rank<=2 = 25 < 33`、`avg_rank 0.658 > 0.538`；
   逐行 `better=0 / worse=19`。
2. 验收 3 不过：`avg_rank 0.134 > 0.131`、`rank<=2` 48（main 49）、逐行 `worse=3`。
3. 验收 4：`yguai→应该 rank=5`（第 6 位）不算「进前 5」；文档 §4 把它记成「4/4 命中」，与 §3.3 矛盾。
4. 逐行 `better`/`worse` 仍用 `paste`（§3.4 / §3.5），违反流程 §4。
5. p99 自述 10.08ms > 8.00ms，跑时负载 4.04；审查侧负载 6.44，同无空闲窗口。

判死结论：条件 (a)（目标在邻近串自己的前 3）分不清「邻近串的强候选」与「本串的错候选」，
`pai→排`、`bs→不是`、`zhi→只` 被 7–8 条邻近借词整体后推，是这条路的口径问题，不是叠门能修。
**不再跑第五轮**；`#496` 保持打开，「编辑距离 1 借词」是否放弃由人决定。队列不补本单。
