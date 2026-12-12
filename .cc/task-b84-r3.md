你在仓库 `~/dev/huixin-ime` 里工作。先读 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

# 任务：B84 第 3 轮——全首字母切法单独生成（`wrzs` / `wurzs` 冷启动进前 5）

closes: no

## 背景

`#467` 的用户可感知目标是「没学过的机器上打 `wrzs` / `wurzs` 也能看到 `无人值守`」。
上一轮（PR #543）已把**诊断开关**做进仓库：`./build/huixin-probe --segments <串>[:切法数]`
直接打印 `Corrector::segments()` 的切法列表。同时量出结论：卡点不是 8 条名额，
而是「四段全缩写路径根本进不了 `segments()` 的 DP」。本单只补这一段。

目录已分层（`#546`）：`Corrector` 等引擎核心在 `src/core/`（`src/core/correction.cpp`），
fcitx5 适配层在 `src/fcitx5/`。下文行号按分层后的文件复核。

## 已核实事实

下面每条都能用仓库现有二进制复跑，开工先核对，数字要逐字一致。

- 目标切法解出来是对的，缺的只是切法本身：
  ```text
  $ ./build/huixin-probe --keys "wu'r'z'shou" | head -3
  0	无人值守	correction=false	rule=-	source=wu'r'z'shou
  1	五人制	correction=false	rule=-	source=wu'r'z'shou
  2	污染者	correction=false	rule=-	source=wu'r'z'shou
  ```
  也就是说：只要 `segments()` 能吐出 `wu'r'z'shou` / `wu'r'zhi'shou`，目标自己会排第 1。
- 全部切法里没有这条路径：
  ```text
  $ ./build/huixin-probe --segments wrzs | head -4
  0	r'za	rule=segment
  1	wa'r'za	rule=segment
  2	wo'r'za	rule=segment
  3	wu'r'za	rule=segment
  count=8
  $ ./build/huixin-probe --segments wurzs | head -4
  0	wu'r'za	rule=segment
  1	wu'r	rule=segment
  2	wu'za	rule=segment
  3	wu'r'sa	rule=segment
  count=8
  ```
- 名额不是卡点（上一轮用原型量过）：把单字母片段代价改成 1、并把长度窗口对首字母放开后，
  `--segments wrzs:3000` 能出 2983 条切法，`r'shou` 在第 29 位、`wu'r'shou` 在第 1812 位，
  但 `wu'r'z'shou` / `wu'r'zhi'shou` 仍各 0 条。当前 `origin/main` 未放开窗口，全表更少：
  `--segments wrzs:100000` = `count=820`、`--segments wurzs:100000` = `count=986`，
  两串全表里 `shou` 一条都没有（`grep -c shou` = 0）。
- 源码上的两道门（行号即当前 `origin/main`，分层后行号会平移，动手前 `git fetch && git merge --ff-only origin/main` + `grep -n` 复核）：
  1. `src/core/correction.cpp`（分层前 `443-452`）：音节片段长度必须落在
     `[syllable.size() - kMaxSyllableCost, syllable.size() + kMaxSyllableCost]`，
     `kMaxSyllableCost = 2`（`:133`）。`shou`(4 字母) 的下界是 2，**1 字母片段直接不进内层循环**——
     这是比名额更靠前的一道门。
  2. `src/core/correction.cpp`（分层前 `425-426`）：每个位置按 `(cost, parts, path)` 排序后只留
     `kMaxSegmentStates = 64`（`:139`）条；`parts=4` 的路径在 `path` 字典序上靠后，中间位置就被挤掉。
     另有一道总代价门 `state.cost + cost > kMaxSegmentCost`（`:458`，`kMaxSegmentCost = 4`，`:136`）。
- 冷启动现状（空数据根，用 `mktemp -d`）：
  ```text
  $ E=$(mktemp -d) && XDG_DATA_HOME=$E ./build/huixin-probe --keys wrzs | head -4
  0	污染指数	correction=true	rule=-	source=wrzs
  1	我日杂	correction=true	rule=segment	source=wrzs
  2	污染砸	correction=true	rule=segment	source=wrzs
  3	蛙人砸	correction=true	rule=segment	source=wrzs
  ```
  全表 61 条无 `无人值守`；`wurzs` 全表 59 条同样没有。
- 热数据（真实 `~/.local/share/huixin`）首条已是 `无人值守`（来自学习通道 `rule=-`），
  `md5sum` 基线：`wrzs` = `5ba22da7985e38353069483d233632f2`，`wurzs` = `044c809d8da22e65abaf6a19e1c7e69a`。
  **本单不许让这两条漂移。**
- `VERSION` 开工时 `cat VERSION` 现读（当前 `0.3.0`），改 `src/` → **第三位 +1**，第二位不动。

## 要做

1. 先复跑上面五条事实，把输出贴进 `docs/verification/b84-r3.md` §1，再动代码。
2. 只改 `src/core/correction.cpp` 一处，二选一（挑能过验收的最小的那个，不要两个都上）：
   - **A：放开长度窗口**——片段长度 `== 1` 且该字母等于某个音节的**首字母**时，不套
     `kMaxSyllableCost` 窗口（仍要付代价，且必须满足「整串吃完」）。注意别把
     「1 字母片段对任意音节」都放进来，否则 `sa`/`se` 这类噪声切法会暴涨。
   - **B：单独一路生成**——在 `segments()` 返回前，对「每个键各当一个音节首字母」的路径
     单独构造一次（键序 → 首字母匹配的音节集合），不参与 `(cost, parts, path)` 的 64 条截断，
     命中后按既有 `CorrectionVariant` 结构追加；原 DP 结果一条不动、顺序不变。
   无论选哪条，判据都是：`--segments wrzs` 与 `--segments wurzs` 里出现 `wu'r'z'shou` 或
   `wu'r'zhi'shou`，且冷启动 `--keys` 前 5 条里有 `无人值守`。
3. 不改门槛：`kMinSegmentKeys` 保持 4；不动 `appendLooseCandidates()`。
4. `VERSION` 第三位 +1（按开工 `cat VERSION` 实际值）。
5. `docs/verification/b84-r3.md`，五节：`1 口径` / `2 改动点与不变量` / `3 原始输出` /
   `4 冷/热对照表` / `5 结论`。

## 不许

- 不动学习通道（`globalTargets_`、局部 `learned` 插入块），不许让热数据 `md5sum` 漂移。
- 不许只抬 `kMaxSegmentVariants` / `kMaxSegmentStates` / `kMaxSegmentCost` 当解法（上一轮已证无效）。
- 不改 `data/typos.tsv`、`src/core/smartset.cpp`、标点判定、翻页键、候选键位，不改 `tests/` 既有期望值。
- 不许在 `/tmp` 写独立 `g++` 试验程序、不许反查 libime 内部表、不许写一次性脚本；
  判据只认 `./build/huixin-probe`、`./build/huixin-replay`、`./build/huixin-perf-probe`、
  `./build/huixin-session-probe` 的原始输出。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `src/core/correction.cpp`（必要时 `src/core/correction.h`）的最小改动。
- `VERSION` 第三位 +1。
- `docs/verification/b84-r3.md`，`## 3. 原始输出` 至少包含：
  - `--segments wrzs` / `--segments wurzs` 的改动后列表（`head -12` 与 `grep -n "shou"`）；
  - 冷启动两条：`XDG_DATA_HOME=<mktemp -d> ./build/huixin-probe --keys wrzs | head -8` 与 `wurzs` 同款；
  - 热数据两条：去掉 `XDG_DATA_HOME`，`head -3` 与 `md5sum`（必须等于上面基线）；
  - 20 条合法串 `--keys | md5sum` 前后一致，20 条全贴；
  - `--mode full --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights`：
    `commits` / `avg_rank` 行 + `awk` 数出的 `rank0 / <=2 / <0`，
    并与 `origin/main` 的**同机同轮**结果逐行比第 7 列，报 `better` / `worse` 条数；
  - `--mode full --holdout 0.2` 的 `rebuilt_weights` 与 `commits` 行；
  - `--cases tests/correction/cases.tsv` 与 `huixin-session-probe --cases tests/session/cases.tsv` 的 `total=` 行；
  - `huixin-perf-probe --repeat 3` 每次的 p99 整行 + 跑之前 `uptime`；
  - `./scripts/build.sh` 末尾 8 行。
- **不要提交、不要推送、不要开 PR**；改完保持工作区有改动即可。

## 预算

墙钟 45 分钟，构建最多 3 次（第 1 次打回后改为见文末「审查意见」：75 分钟 / 4 次）。上一轮教训是「分析吃掉整窗」：
**第 3 次 Bash 之前必须先写出 `docs/verification/b84-r3.md` 骨架**（五节标题 + 口径写满），
**第 8 次 Bash 之前必须改过 `src/`**。一次 Bash 只跑一条命令。
第 30 分钟 `./scripts/build.sh` 必须通过；第 40 分钟四个门槛数字落盘。
到第 40 分钟还差，就把实测值与差值写进 §5 交判死文档，不要继续试、不要改任务范围。

## 验收（逐条给数字，缺一条就是没做完）

1. 冷启动 `wrzs`：`无人值守` 在候选表内、名次 **≤4**；`wurzs` 同样 **≤4**。
2. 热数据：`wrzs` / `wurzs` 首条仍是 `无人值守`，`md5sum` 等于
   `5ba22da7985e38353069483d233632f2` / `044c809d8da22e65abaf6a19e1c7e69a`。
3. `--mode full`：`rank0` 不低于同机 main、`avg_rank` 不高于同机 main，逐行 `worse=0`
   （main 侧 `rank<0` 的串才允许新进表）。
4. `--holdout 0.2`：`top1` 不低于同机 main。
5. 20 条合法串（含 `wrz`、`wrzsx`、`wurenzhishou`、`wrzs` 之外的 3–6 键串）解码不变。
6. `huixin-perf-probe --repeat 3`：`uptime` 1 分钟负载 < 1.0 后跑，三次 p99 最大值 **≤ 8.00 ms**。
7. `--cases tests/correction/cases.tsv` = `total=34 pass=34 fail=0`；session 全过。

## 审查意见（第 1 次打回，2026-12-13）

上一轮（PR #555，分支 `task/task-b84-r3-1213004713`，commit `4f1dee7`）的交付物是
**只有一份验收文档、`src/` 零改动**，冷启动两条串里目标都没进候选表。原型试完就回退，
等于没做。本轮以本节为准，与上文冲突时听本节。

### 已由审查方复核的事实

```text
$ git diff --stat origin/main -- src/ data/ CMakeLists.txt VERSION
（空）
$ XDG_DATA_HOME=$(mktemp -d) ./build/huixin-probe --keys wrzs | head -5
0	污染指数	correction=true	rule=-	source=wrzs
1	我日杂	correction=true	rule=segment	source=wrzs
2	污染砸	correction=true	rule=segment	source=wrzs
3	蛙人砸	correction=true	rule=segment	source=wrzs
4	围绕自身	correction=false	rule=-	source=wrzs
$ ./build/huixin-probe --segments wrzs:100000 | grep -c "r'shou"
0
```

也就是说 `origin/main` 上全表都没有 `…shou` 切法。

### 本轮直接走 B 路线，不要再试 A

上文「已核实事实」里已有结论：把单字母片段代价改成 1、放开长度窗口后，
`--segments wrzs:3000` 能出 2983 条，`r'shou` 在第 29 位、`wu'r'shou` 在第 1812 位，
但 `wu'r'z'shou` / `wu'r'zhi'shou` 仍各 0 条——DP 在**中间位置**就被
`(cost, parts, path)` 的 64 条截断挤掉了，放开窗口只是把噪声切法一起抬上来。
所以本轮：

1. 只做 B：在 `segments()` 返回前，对「每个键各当一个音节首字母」这条路径**单独构造一次**，
   不进入 64 条截断、不进 `state.cost + cost > kMaxSegmentCost` 门。
2. 构造方式：键序 → 每位取以该字母开头的音节集合（`shou`/`shao`/`sheng` 等都要有），
   笛卡尔展开后按既有 `CorrectionVariant` 结构追加在 DP 结果之后；DP 结果一条不动、顺序不变。
   展开数量要封顶（取每个位置候选音节的高频前几个，上限写进代码常量），
   不许让 `--segments wrzs:100000` 从 821 条暴涨到几万条。
3. 判定线（必须逐条贴原始输出）：
   - `./build/huixin-probe --segments wrzs | grep -c "wu'r'z'shou\|wu'r'zhi'shou"` ≥ 1；
   - `--segments wurzs` 同上 ≥ 1；
   - 冷启动 `--keys wrzs` / `wurzs` 前 5 条里有 `无人值守`（名次 ≤4）。
4. **不许再以「原型失败」回退成零改动结案**。B 若在预算内做不出来，就把 B 的中间态
   （改了一半的代码 + 实测差值 + 卡在哪一行）留在 `src/` 和验收文档 §5 里交判，
   由审查方决定下一步；空交付不可接受。

### 其余必跑项（上一轮跳过的）

- `uptime` 1 分钟负载 ≥1.0 时**等**：`sleep 60` 后重看，最多等 15 分钟再跑 perf；不许跳过。
- `--mode full` 与 `--holdout 0.2` 必须跑，与同机 `origin/main` 对照，贴 `better`/`worse` 条数。
- 20 条合法串要贴**改动前**与**改动后**两列 `md5sum`，只贴一列视为没测。
- `VERSION` 第三位 +1（动 `src/` 就必须改）。

### 预算（覆盖上文）

墙钟 75 分钟，`./scripts/build.sh` 最多 4 次。第 10 分钟前必须改过 `src/core/correction.cpp`，
第 45 分钟前 `--segments` 判据落地，第 65 分钟前七个验收数字全部落盘。

## 审查意见（第 2 次打回，2026-12-13）

上一轮 PR #559（分支 `task/task-b84-r3-1213022448`，commit `ab0d17c`）功能做出来了，
验收 1–5、7 全部通过，卡在两处。本节与上文冲突时听本节。

### 审查方实测（这些数字可以直接复跑）

通过的：

```text
冷启动 wrzs / wurzs：无人值守 名次都是 1（rule=segment）
热数据 md5：5ba22da7985e38353069483d233632f2 / 044c809d8da22e65abaf6a19e1c7e69a
full：top1=0.978 / 0.978，avg_rank 0.130 / 0.131，report-diff moved=1 better(dygwei 50→48) worse=0
holdout：top1=0.893 / 0.893，avg_rank 0.535 / 0.538
20 条合法串 md5：20/20 与 main 相同
cases 34/34，session 37/37
check-deb：total=36 pass=36 fail=0
```

不通过的（同机交替跑，main 构建与交付构建各 `--repeat 3`，看 `worst_p99`）：

```text
main 9.89ms / 10.39ms / 9.85ms
本单 12.04ms / 13.39ms / 12.46ms      gate_ms=8.00 rounds_over=3 gate=0（每轮）
```

三次交替本单都比 main 高 2.2–3.0 ms（约 +25%），`p50` 持平、`p95` 高 0.4–0.6 ms。
本机 1 分钟负载 3.1–4.3（常驻虚拟机进程占 ~83% CPU），8.00 ms 的绝对线测不了，
但「比 main 慢」不吃绝对线，仍是缺陷。

### 下一轮必须做的

1. **`segments()` 不许超 `limit`。** 头文件写「最多 limit 条」，实测冷启动
   `--segments wrzs`（limit=8）返回 `count=11`——DP 8 条 + 缩写 3 条；
   `src/core/pinyin_core.cpp:2199`、`:2745` 会按返回值逐条 `decodeInto()`，
   等于每个切不开的 4–6 键串多解 3 次 libime 句子分，这就是第 1 条的回退来源。
   缩写条数要占名额：DP 只取 `limit - abbrevPaths.size()`，DP 前缀顺序不动。
   判据：冷启动 `--segments wrzs:8` 与 `--segments wurzs:8` 的 `count<=8`
   且仍含 `wu'r'z'shou`。
2. **降缩写 DFS 的单位成本。** 现在每个节点新建 `std::string`（`bare`）、
   每层 `abbrevChoices()` 返回新 `vector`、每个后缀做 `syllables().contains()`
   查表，节点上限 512 对「最多出 3 条」过宽。复用缓冲、节点上限降到 64 量级。
3. **给 `learnedKeys_` 补一条用例**（有学习记录的键不出缩写路径）。
   现在热数据不漂移只靠人工 `md5sum` 复核，以后改权重表格式会静默漂移。
4. 清掉 `src/core/correction.cpp` 新段之间的三行连续空行。
5. 验收文档 §3.8 要贴 **main / 本单交替各 ≥2 轮**的 p99 原始行；
   只贴单向顺序的两轮不算同档证据。

### 不许

- 不许把 p99 这条记成「忙机不可测」就结案：交替对照是能做的，回退是实测的。
- 不许为了压 p99 去砍 `--mode full` / `--holdout` 已经拿到的数字（验收 3、4 已过，不许回流）。

### 预算（覆盖上文）

墙钟 60 分钟，`./scripts/build.sh` 最多 3 次。第 10 分钟前改过
`src/core/correction.cpp`（`limit` 占用 + 成本），第 25 分钟前 `--segments …:8` 判据落地，
第 45 分钟前交替 p99 两组跑完。

## 审查意见（第 3 次打回，2026-12-13）

PR #563（分支 `task/task-b84-r3-1213041302`，commit `b427fcb`）打回，两条理由：
验收文档只有骨架；验收 6（p99）仍比 main 慢。本节与上文冲突时听本节。

### 审查方实测（独立 worktree 全新构建，可直接复跑）

通过的：

```text
./scripts/build.sh 通过；--deb + check-deb: total=36 pass=36 fail=0
--segments wrzs:8 / wurzs:8: count=8，各含 wu'r'z'shou（limit 占用已修好）
冷启动（XDG_DATA_HOME=空目录）wrzs / wurzs: 无人值守 名次 1
热数据（真实根）md5: wrzs 5ba22da7985e38353069483d233632f2、
                    wurzs 044c809d8da22e65abaf6a19e1c7e69a，与 main 逐字相同
full: main 与本单均 commits=2834 top1=0.978；awk rank0/<=2/<0 = 2784 49 31 两列相同；
      report-diff moved=1（dygwei 50→48）worse=0
holdout: commits 555→557；绝对 top1 505=505、top3 34→36、miss 7→5
20 条合法串 md5: 20/20 相同
cases 34/34；session 37/37；split 13/13（含新增 learned_key 用例）
```

不通过的：

```text
验收 6（同机交替，各 --repeat 3，看 worst_p99）
main 8.37ms / 8.16ms / 8.00ms
本单 9.59ms / 9.01ms / 9.23ms      gate_ms=8.00，本单每轮 rounds_over=3 gate=0
```

比上一轮（+2.2–3.0 ms）好，但仍稳定高 0.8–1.2 ms，`p50` 持平、只有 p99 抬。
文档：`docs/verification/b84-r3.md` 只有 34 行，§2–§5 全是「（待填）」，
PR 正文「## 验证」同样只有「（待填）」——门禁 1/2 不满足。

### 第 4 轮怎么做（覆盖上文 B 路线）

1. **不要从零重做。** 本轮 `src/` 改动已被审查方实测通过（除 p99），接回来再压：
   `git show b427fcb:src/core/correction.cpp > src/core/correction.cpp`、
   `git show b427fcb:src/core/correction.h > src/core/correction.h`、
   `git show b427fcb:tools/split_probe.cpp > tools/split_probe.cpp`，
   然后只动 `segments()` 里缩写路径的生成时机与成本。
2. **根因线索**：每条 4–6 键串多出 1–2 条 segment 变体，
   `src/core/pinyin_core.cpp` 对每条变体各做一次 libime 整句解码，所以 p50 不动、p99 抬。
   方向（选一条，先量再改）：只在 DP 结果里**没有能吃完整串的切法**时才生成缩写路径
   （`wrzs` 就是这种）；或把缩写变体延后到主候选不足时才解码。
   不许用减少 `--mode full` / holdout 已达标数字的办法换 p99。
3. **判定线**：同机 main / 本单交替各 ≥3 轮 `--repeat 3`，本单每轮 `worst_p99` 与两侧
   main 均值的差 **≤ 0.3 ms**，且不得有单轮高出 > 0.5 ms；同时贴 `uptime`。
   绝对 8.00 ms 线在忙机（1 分钟负载 > 1.0）只作参考，不能当唯一判据，也不能当挡箭牌。
4. **文档先落地**：第 1 次 Bash 之后立刻建 `docs/verification/b84-r3.md` 五节骨架，
   §3 从第一条探针输出开始逐条追加；提交里出现「（待填）」即判废。
5. 验收 1–5、7 的写法不变，按上节判据复跑并贴原始输出。

### 预算（覆盖上文）

墙钟 45 分钟，`./scripts/build.sh` 最多 3 次。第 15 分钟前接回代码并改过
`src/core/correction.cpp`，第 30 分钟前交替 p99 两组跑完，第 40 分钟前文档 §3 写满。
