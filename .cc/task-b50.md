# 任务：学习数据总览——`settings learn stats`（task-b50，Closes #380）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`learn list` 全表、`learn doctor` 只看病态、`learn explain` 单串下钻，三样都答不了
「一共学了多少、散在多少串、有没有刷满上限」。加一个只读总览，一条命令看全。

## 已核实事实

- `tools/settings.cpp:820` `learnList`；`tools/settings.cpp:1011` `learnDoctor`；
  `tools/settings.cpp:1120` `runLearn` 的分派链（`list|drop|export|import|reset|doctor`）。
- `huixin::GlobalLearner::size()`（`src/global_learner.cpp:891`）返回正向表条数（w>0）；
  `suppressCount()`（`src/global_learner.cpp:904`）返回抑制表条数；
  `badLineCount()` 返回上次读盘跳过的坏行数（`src/global_learner.h` 内声明）。
- `LearnConfig::maxEntries = 2000`（`src/global_learner.h:26`），
  `listSuppressions()` 与 `listEntries()` 都是只读快照。
- `path()` 返回 `weights.tsv` 的绝对路径（`src/global_learner.h:143`）。
- `--selftest` 现有第 40 项是 `learn doctor 四档与 --fix`（`tools/settings.cpp:2126` 起），
  第 41 项由 b49 加；本轮接在其后，实际编号以开工时代码里的 `harness.check` 顺序为准。
- 退出码 `kExitOk=0 / kExitFail=1 / kExitUsage=2`（`tools/settings.cpp:36-38`）。

## 要做

1. `tools/settings.cpp` 加 `learnStats(root, out, err)`。只读，不调 `decay/unlearn/dropEntry`，不写盘。
2. 输出顺序固定，`<TAB>` 分隔：
   ```
   path=<绝对路径>
   entries=<n>	max=<2000>	suppress=<m>	bad=<k>
   patterns=<p>
   top	<pattern>	<n>	<best w 四位>
   ```
   `top` 行最多 5 条，按该串正向目标数降序、同数按 pattern 字典序；
   `best w` 取该串正向条目里最大的 w。没有 `top` 行时仍打印 `patterns=0` 且不输出 `top`
   （数据为空时 `top` 一行都没有，不是打一行空）。
3. `runLearn` 接 `stats`：`argc` 必须是 3，否则 `usage` + `kExitUsage`；
   `usage()`（`tools/settings.cpp:2192` 起）补一行 `learn stats（只读总览）` 与一句说明。
4. `--selftest` 第 42 项：临时根造 3 个串共 6 条正向（`pian` 3 条、`chang` 2 条、`guo` 1 条）
   与 1 条抑制，断言 `entries=6`、`suppress=1`、`patterns=3`、`top` 首行是 `pian`、
   调用 `learnList` 前后输出逐字节一致。若 b49 未落地，第 41 项不存在，则本项顺延为 41 但
   在文档里写明实际编号。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/global_learner.*`、`src/huixin.cpp`、`tools/replay.cpp`、`CMakeLists.txt`、
  `data/`、`assets/`；只动 `tools/settings.cpp`、`VERSION`、验收文档。
- 不改 `list/drop/export/import/reset/doctor/explain` 现有输出与退出码。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/settings.cpp` 的 `learn stats` 与自检项；`VERSION` 第三位 +1。
- `docs/verification/b50.md`，必须有 `## 3. 原始输出`：
  - 临时数据根上 `learn stats` 的原始输出与 `echo $?`（含一次空数据根）；
  - 调用前后 `learn list` 的 `sha256sum` 两行；
  - `./build/huixin-settings --selftest` 末尾 `total=` 行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的包名一行；
  - `## 4. 结论` 逐条打勾。

## 预算

最多 20 轮，构建最多 3 次。第 4 轮结束前 `learn stats` 在有数据与空数据根上都跑通；
到 20 轮只交判死说明（写清卡在哪一条），不硬撑。
