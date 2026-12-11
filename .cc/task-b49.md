# 任务：学习记录解释——`settings learn explain`（task-b49，Closes #376）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`learn list` 只导正向表，`learn doctor` 只看四类病态，两样都不回答最常见的问题：
「为什么这个词排第一」「我删过的词怎么又冒出来」「它到底学没学到、什么时候学的」。
用户只能拿整表肉眼扫，而且只看得到 `w / nEff / sessions / source` 四列，时间戳被丢掉。
这一单补一个按串下钻的只读命令，把正向与抑制两张表同一个串下的条目摊开。

## 已核实事实

- `tools/settings.cpp:993` `runLearn` 认 `list|drop|export|import|reset|doctor`；
  `learnList`（`tools/settings.cpp:819`）输出 `pattern target w nEff sessions source`
  加末行 `total=`，不打印 `first/last`。
- `huixin::LearnedRecord`（`src/global_learner.h:58`）字段：`pattern target w nEff sessions
  first last source`，其中 `first/last` 是 ISO 字符串（`src/global_learner.cpp:950` 用 `formatIso`）。
- `GlobalLearner::find(pattern,target)`（`src/global_learner.cpp:936`）**只查正向表**，
  `w<=0` 也算没有；抑制条目查不到。
- `listSuppressions()`（`src/global_learner.cpp:988`）返回全部抑制条目，按 w 降序；
  `badLineCount()` 返回上次读盘跳过的坏行数。两个都是 b48 加的只读访问器。
- `suppression(pattern,target)`（`src/global_learner.cpp:573`）返回按半衰期衰减到此刻的抑制强度，
  低于 `kSuppressFloor=0.01` 返回 0；`kSuppressWeight=0.30`（`src/global_learner.h:177-181`）。
- 半衰期 `halfLifeDays=30.0`、每串目标上限 `maxTargetsPerPattern=8`（`src/global_learner.h:35,39`）。
- 退出码 `kExitOk=0 / kExitFail=1 / kExitUsage=2 / kExitNotFound=4`（`tools/settings.cpp:36-39`）。
- `--selftest` 的第 40 项是 `learn doctor 四档与 --fix`（`tools/settings.cpp:2126` 起），
  临时数据根 + `learnDoctor(...)` 直调，末尾断言固定字符串。

## 要做

1. `tools/settings.cpp` 加 `learnExplain(root, pattern, target, out, err)`，
   `target` 空串表示只按串列。全程只读：不调 `undo/dropEntry/decay`，不触盘写。
2. 只给串时的输出（顺序固定，`<TAB>` 分隔）：
   ```
   pattern=<串>
   positive=<n>	suppress=<m>	truncated=<yes|no>
   P	<target>	<w 四位>	<nEff>	<sessions>	<first>	<last>	<source>
   ...
   S	<target>	<w 四位>	<first>	<last>
   ...
   ```
   `P` 行取 `listEntries()` 里该 pattern 的条目，保持其 w 降序；`S` 行取
   `listSuppressions()` 里该 pattern 的条目，同样 w 降序。`truncated` 按正向条数
   `> maxTargetsPerPattern` 判。两张表都空 → 退出码 4，只打印 `pattern=<串>` 与三个零计数行。
3. 给了词时的输出：
   ```
   pattern=<串>	target=<词>
   positive=<0|1>	w=<四位>	nEff=<n>	sessions=<n>	first=<ISO|->	last=<ISO|->	source=<src|->
   suppress=<四位>	visible=<yes|no>
   ```
   `positive` 与各字段用 `find()`；`suppress` 用 `suppression()`，格式 `%.4f`；
   `visible=yes` 当且仅当正向表里有这条（与 `learn list` 口径一致）。
   两张表都没有这条 → 退出码 4，仍然打印键行与 `positive=0`、`suppress=0.0000`、`visible=no`。
4. `runLearn` 接 `explain`：`argc` 必须是 4（只有串）或 5（串+词），否则 `usage` +
   `kExitUsage`。`usage()`（`tools/settings.cpp:2298` 起）补一行
   `learn explain <缩写> [<词>]（查不到时退出码 4）` 与两句说明。
5. `--selftest` 加第 41 项：临时根造 `pian 便 0.5000`、`pian 片 0.1200`、
   `pian 片 0.3000`（抑制）与另一串 `chang 肠 0.1300`。断言：
   - 只给串：`positive=2`、`suppress=1`、有两行 `P` 一行 `S`，退出码 0；
   - 给词 `片`：`positive=1`、`suppress=0.3` 附近、`visible=yes`；
   - 给不存在的一对：退出码 4 且输出含 `positive=0`；
   - 再跑一次 `learn list`，输出与调用前逐字节相同（证明 explain 不写盘）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/global_learner.*`、`src/huixin.cpp`、`tools/replay.cpp`、`CMakeLists.txt`、
  `data/`、`assets/`；只动 `tools/settings.cpp`、`VERSION`、验收文档。
- 不改 `list/drop/export/import/reset/doctor` 现有输出与退出码。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/settings.cpp` 的 `learn explain` 与第 41 项自检；`VERSION` 第三位 +1（0.2.29 → 0.2.30）。
- `docs/verification/b49.md`，必须有 `## 3. 原始输出`：
  - 临时数据根上三条命令的原始输出与 `echo $?`：只给串、给词、给不存在的一对；
  - 同一份数据 `learn list` 调用前后的 `sha256sum` 两行（证明只读）；
  - `./build/huixin-settings --selftest` 末尾 `total= 41 pass= 41 fail= 0`；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的包名一行；
  - `## 4. 结论` 逐条对上面的验收点打勾。

## 预算

最多 6 轮，构建最多 3 次。第 2 轮结束前 `learn explain` 的两条调用路径都要能跑通；
到预算还没做完就停，把现状写进验收文档，不硬撑。
