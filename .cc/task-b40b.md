# 任务：`learn drop` 找不到条目返回 4（task-b40b，Refs #322）

closes: no

## 背景

#322 第 2 条要求 `learn drop <缩写> <词>`「删到返回 0、找不到返回 4」。PR #338 已把
list/drop 做进 `main`，但找不到条目时返回的是 `1`（`kExitFail`），与需求不符；本单只补
这一个退出码，list 输出、undo 语义、其它子命令一概不动。#322 已关，本单用 `Refs #322`。

## 已核实事实

- `origin/main` = `95b0f72`，`VERSION` = `0.2.22`。
- `tools/settings.cpp:4`：`// 退出码：0 成功，1 取值或 IO 失败，2 用法错误。`；
  第 35–37 行是 `kExitOk = 0`、`kExitFail = 1`、`kExitUsage = 2`。
- `learnDrop()` 在第 677 行，结尾是 `return removed ? kExitOk : kExitFail;`。
- 自检第 19 条在第 1198–1220 行；`again` 现在断言 `learnDrop(...) == kExitFail`，
  断言名「learn drop 后少一条」。
- `GlobalLearner::undo()`（`src/global_learner.cpp`）找不到条目返回 `false`，语义不改。
- 现有自检 19 条，末行 `total=19 pass=18 fail=1`。唯一 FAIL 是既有的第 5 条
  「list 含 14 项」，在 `origin/main` 上同样失败（配置项已增到 15 个），本单不碰它。

## 要做

1. 加常量：`tools/settings.cpp` 第 37 行后加 `constexpr int kExitNotFound = 4;`，
   只给 `learn drop` 找不到条目用，别处不许用。
2. `learnDrop()`（第 677 行）：没删到返回 `kExitNotFound`（4），删到仍是 `kExitOk`（0）；
   打印的 `removed=<0|1>` 不变。
3. 头部注释第 4 行改成 `// 退出码：0 成功，1 取值或 IO 失败，2 用法错误，4 learn drop 找不到条目。`
4. `usage()` 的 `learn drop` 那行后面补一句：删不到时退出码 4。
5. 自检第 19 条：`again` 改成断言 `kExitNotFound`，断言名改成
   「learn drop 再删返回 4」；三条新自检的其它断言不动，旧 16 条一行不改。
6. `docs/verification/b40b.md`：按下面的交付物写原始输出与结论。
7. `VERSION` 第三位 +1：按开工时 `origin/main` 上的实际值加一，不许写更小的数。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `learn list` 的输出与退出码、不改 `phrase` 子命令、不改 `GlobalLearner` 的任何语义。
- 不把 `kExitNotFound` 用到别的子命令；`kExitFail` 仍表示取值或 IO 失败。
- 不动旧 16 条自检、不修第 5 条「list 含 14 项」（另案）。
- 不做 GUI、不读写 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/settings.cpp` 的 `kExitNotFound`、`learnDrop()` 返回值、头部注释、`usage()`、自检第 19 条；
  `VERSION`。
- `docs/verification/b40b.md`，必须有 `## 3. 原始输出`：
  - 临时数据根写一条 `weights.tsv` 后 `learn drop ni 你`（`removed=1`、退出码 0）；
  - 同一条再 `learn drop ni 你`（`removed=0`、退出码 **4**），附 `echo exit=$?`；
  - `learn drop ni`（参数不够，退出码 2）；
  - `huixin-settings --selftest` 末三行（新断言 PASS 与 `total=/pass=/fail=`）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条写：三处退出码（0/4/2）、自检新增断言是否 PASS、旧 16 条是否一行没改。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 2 次。第 15 轮之前 `learn drop` 重删必须打出 `exit=4`；
做不到就停下，把卡点写进验收文档。
