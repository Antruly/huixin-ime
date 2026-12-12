# 任务：冷启动切分认单字母音节缩写——`wrzs` / `wurzs` 在没学过的机器上也进前 5（b84，Closes #467）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

#467 的用户可感知目标（`wrzs` / `wurzs` → 无人值守）在本机**靠学习权重**已经达成——真实
`~/.local/share/huixin` 下首条就是它。但那条路只对「已经打过一次」的机器有效：换一台没学过的新装机器，
`无人值守` 一条候选都不出现（下面「已核实事实」第 3 条是空的 grep 结果）。本单补的是**冷启动**
那一段：`Corrector::segments()` 的切分代价认「单字母 = 一个音节的首字母」。

## 已核实事实

下面每条都在 `origin/main = 883b6b6`（`VERSION=0.2.53`）上实跑过，开工先复跑核对，数字要逐字一致。

- 冷启动（空数据根，临时目录用 `mktemp -d`，不要在仓库里建）：

  ```text
  $ E=$(mktemp -d) && XDG_DATA_HOME=$E ./build/huixin-probe --keys wrzs | head -6
  0	污染指数	correction=true	rule=-	source=wrzs
  1	我日杂	correction=true	rule=segment	source=wrzs
  2	污染砸	correction=true	rule=segment	source=wrzs
  3	蛙人砸	correction=true	rule=segment	source=wrzs
  4	围绕自身	correction=false	rule=-	source=wrzs
  5	为人做事	correction=false	rule=-	source=wrzs
  count=61

  $ XDG_DATA_HOME=$E ./build/huixin-probe --keys wurzs | head -6
  0	污染指数	correction=true	rule=-	source=wurzs
  1	污染在	correction=true	rule=segment	source=wurzs
  2	污染四	correction=true	rule=segment	source=wurzs
  3	无染色	correction=true	rule=segment	source=wurzs
  4	污染知识	correction=false	rule=-	source=wurzs
  5	污染者是	correction=false	rule=-	source=wurzs
  count=59
  ```

  两条 grep `无人值守` 都是**空输出**：目标根本不在候选表里（62 / 60 条全表也没有）。

- **第 1 轮怎么死的（审查侧核对原始日志）**：`timeout 2700` 用满、`src/` 零改动被出队
  （`.cc/logs/cc-task-b84.md-1212191744.log`）。154 次工具调用里 153 次是 `Bash`、`Write`/`Edit`
  一次没有；`/tmp/inner_test.cpp` 那类自建 `g++` 试验程序（去反查 libime 内部音节表）吃掉约 40 分钟。
  本单第 2 轮不许再走这条路。

- **审查侧划过的两条边界（最小原型，不入库，只用来省轮次）**：

  1. 只抬常量：`kMaxSyllableCost 2→3`、`kMaxSegmentCost 4→9`、`kMaxSegmentStates 64→512`，
     重建后 `--keys wrzs` / `wurzs` 的 61 / 59 条里**仍然没有** `无人值守`。
  2. 再在 `alignCost()`（`src/correction.cpp:149`）里给「片段只有 1 个字母且等于音节首字母」
     直接返回代价 1，其余不动；重建后目标仍不在候选表（`wrzs` 前六变成
     `污染指数 / 染色 / 人三 / 日杂 / 围绕自身 / 为人做事`）。

  结论：卡点**不是** `kMaxSyllableCost` / `kMaxSegmentCost` 这一个常量，这两个改法别再重复试。

- 名额才是可疑点（三个，要分开量）：
  - `segments()` 只返回 `kMaxSegmentVariants = 8` 条切法（`src/pinyin_core.cpp:74`），排序键
    `(cost, parts, path)`；单字母缩写切法代价最高，很可能连这 8 条都进不去。
  - 每种切法只取 `kPerSegmentVariant = 5` 条（`:77`）。
  - 整段最多 `kMaxSegmentCandidates = 20` 条（`:75`，落位在 `:2259`）。

- 真实权重下（`~/.local/share/huixin`，有 `wrzs → 无人值守 1.0000`）：

  ```text
  $ ./build/huixin-probe --keys wrzs | head -3
  0	无人值守	correction=false	rule=-	source=wrzs
  1	污染指数	correction=true	rule=-	source=wrzs
  2	我日杂	correction=true	rule=segment	source=wrzs
  ```

  首条来自学习通道（`rule=-`），**不是**切分通道。本单不许动这一路，也不许让它掉名次。

- 代码落点（已读，行号即当前 main）：
  - `Corrector::segments()`：`src/correction.cpp:372`，返回 `std::vector<CorrectionVariant>`。
  - 切分候选入口：`src/pinyin_core.cpp:2203`（`if (!corrector_ || decodeKeys.size() < kMinSegmentKeys ...)`），
    `kMinSegmentKeys = 4` 在 `src/pinyin_core.cpp:81`。`wrzs`(4) 与 `wurzs`(5) 都进得来，问题在代价而不是门槛。
  - 宽松回捞：`appendLooseCandidates()` `src/pinyin_core.cpp:2387`（`rule=-` 的那些来自这里 / 直接解码）。
- 基线指标（main `1febb5a`，权重指主工作区 `build/m9-weights`）：

  ```text
  full    : commits=2834 top1=0.978 top3=0.995 avg_rank=0.131 miss=2  rank0=2784 <=2=2833 <0=31 rows=2941
  holdout : rebuilt_weights=1049 commits=559 top1=0.893 top3=0.950 avg_rank=0.538
  correction cases: total=34 pass=34 fail=0
  session    cases: total=37 pass=37 fail=0
  ```
- `VERSION` 基数开工时现读（`cat VERSION`，本单落笔时 `0.2.54`），本单改 `src/`，**第三位 +1**，第二位不动。

## 要做

1. **先加诊断开关再动代码**：在 `tools/` 里给 `huixin-probe` 加 `--segments <串>`，只读
   `Corrector::segments(keys, 8)` 的返回并逐条打印 `path`；把 `wrzs` / `wurzs` 的切法列表原样落盘。
   `tools/` 改动不触发 `VERSION` 门禁。上一轮的教训就是没先看这 8 条切法就去翻 libime 内部。
2. **按上一步的分叉改 `src/` 一处**（只挑一处，别一起改）：
   - 切法里没有 `wu'ren'zhi'shou` → 改 `segments()` 的排序或给「单字母缩写」单独一档代价，
     让它进得了 8 条名额；
   - 切法在列但解不出、或被 `kPerSegmentVariant` / `kMaxSegmentCandidates` 截掉 → 改名额分配，
     别动 `kMaxSegmentCost`。
   `wrzs` / `wurzs` 都应解出 `wu'ren'zhi'shou`（`wu` 完整音节 + `r`/`z`/`s` 缩写），
   `sa`/`se` 这类明显更差的切分要让位——把「整串吃完 + 每个音节至少一键」作为优先项。
3. **不改门槛**：`kMinSegmentKeys` 保持 4；不放宽 `appendLooseCandidates()` 的下限（放宽救不了纯首字母串，历史实测只把目标推到第 21 名）。
4. `VERSION` 第三位 +1（按开工 `cat VERSION` 实际值）。
5. `docs/verification/b84.md`，五节：`1 口径` / `2 改动点与不变量` / `3 原始输出` / `4 两个目标的冷/热对照表` / `5 结论`。

## 不许

- 不改 `data/typos.tsv`、`src/smartset.cpp`、标点判定、翻页键、候选键位、`tests/` 既有用例的期望值。
- 不动学习通道（`globalTargets_` / 局部 `learned` 插入块）、不改 `kMaxTotalCandidates`、不改模糊音上限。
- 不在 `keyEvent` 里加 IO / 网络 / 大分配。
- 不用「调权重 / 调参选出来的那一档」当验收；不改门槛、不剔分母。
- 不许在 `/tmp` 写独立 `g++` 试验程序，也不许反查 libime 内部表（`getInnerSegment` 一类）。
  上一轮 40 分钟耗在这里、整轮零改动；判因只用仓库探针与源码阅读。
- 不许直接抬 `kMaxSegmentVariants`（8）当解法。历史 b35 把名额 8→128 判过越权；
  真要动名额，先在文档里量出「被名额卡掉的切法名次」再谈。
- 不许在 `/tmp` 写模拟器或自造计数；判据只认 `./build/huixin-probe`、`./build/huixin-replay`、
  `./build/huixin-perf-probe`、`./build/huixin-session-probe` 的原始输出。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `src/correction.cpp`（必要时 `src/correction.h`）的最小改动，按 §要做 1。
- `VERSION` 第三位 +1（按开工时 `cat VERSION` 实际值）。
- `docs/verification/b84.md`，`## 3. 原始输出` 至少包含（原始行，不许改写）：
  - `--segments wrzs` 与 `--segments wurzs` 的切法列表（改动前）与改动后同款；
  - 冷启动两条：`XDG_DATA_HOME=<mktemp -d> ./build/huixin-probe --keys wrzs | head -8` 与 `wurzs` 同款；
  - 热数据两条：同样命令去掉 `XDG_DATA_HOME`，`head -3`；
  - `--keys wrzs | md5sum` 与 `--keys wurzs | md5sum` 的**改动前 / 改动后**（改动前那条开工前就抓）；
  - `--mode full` 的 `commits` / `avg_rank` 行 + `awk` 数出的 `rank0 / <=2 / <0`；
  - `--mode full --holdout 0.2` 的 `rebuilt_weights` 与 `commits` 行；
  - `--cases tests/correction/cases.tsv` 与 `huixin-session-probe --cases tests/session/cases.tsv` 的 `total=` 行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4` 一节是两项 × 冷/热 的对照表（名次、是否在表、来源 `rule=`）。
- **不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

墙钟 45 分钟（`supervisor.sh` 用 `timeout 2700` 卡死），构建最多 3 次。第 1 轮就是撞这条线、零改动被出队。

**上一轮（`task/task-b84-1212191744`）整窗 153 次 Bash、1 次 Read、零次写文件**，最后停在
「time budget is tight，先建文档骨架」那句话上被掐断。这轮反过来：**第 3 次 Bash 之前必须先写出
`docs/verification/b84.md` 骨架**（五节标题 + 口径写满），**第 8 次 Bash 之前必须改过 `src/`**，
并把 `--segments wrzs` / `wurzs` 的输出贴进文档。

- 一次 Bash 只跑一条命令，不要串联探索；不写仓库外的一次性脚本（`/tmp/*.py`、`python3 -c` 一律不许），
  `awk` 只用于贴报表列。
- 基线探测只做三次：冷启动 `wrzs`、冷启动 `wurzs`、热数据 `md5sum`。三次抓完就动代码，
  不要在 `grep`/`read` 里找根因找满半小时。
- 墙钟到第 30 分钟 `./scripts/build.sh` 必须通过；第 40 分钟前四个门槛数字落盘。
  到第 40 分钟门槛还差，就把实测值与差值写进 §5 交判死文档，不要继续试，也不要改任务范围。

## 验收（逐条给数字，缺一条就是没做完）

1. 冷启动 `wrzs`：`无人值守` 出现在候选表，名次 **≤4**（前 5）；`wurzs` 同样 **≤4**。
2. 热数据（真实 `~/.local/share/huixin`）：`wrzs` / `wurzs` 首条仍是 `无人值守`，输出 `md5sum` 与改动前一致。
3. `--mode full --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights`：`rank0 ≥ 2784`、`avg_rank ≤ 0.131`；
   逐行比 main 与分支两份 tsv 第 7 列，报 `better` / `worse` 条数，`worse` 里掉 ≥5 名的要逐条列出并说明。
4. `--holdout 0.2`：`top1 ≥ 0.893`、`avg_rank ≤ 0.538`。
5. 合法拼音串解码不变：抽样 20 串（含 `wrz`、`wrzsx`、`wurenzhishou`、`wrzs` 之外的 3–6 键串）
   `--keys | md5sum` 前后一致，20 条全贴。
6. `huixin-perf-probe --repeat 3`：先 `uptime` 确认 1 分钟负载 < 1.0；三次 p99 最大值 **≤ 8.00 ms**，贴每一行。
7. `--cases tests/correction/cases.tsv` = `total=34 pass=34 fail=0`；`huixin-session-probe --cases tests/session/cases.tsv` 全过。
