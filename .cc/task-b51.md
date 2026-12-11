# 任务：学习回滚入口——`settings learn undo`（task-b51，Closes #384）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

引擎早就有 `undoLast()`（回滚最近的 选择 / 拼装 / 会话结算 / 撤销抑制，一步一层，栈深 32），
但命令行没有入口。误选一次、或者 `learn doctor --fix` 删错一条，用户只能整表导出再手改。
这一单把它接到 CLI，一行命令撤回一步。

## 已核实事实

- `huixin::GlobalLearner::undoLast()` 声明在 `src/global_learner.h:140` 附近，
  实现在 `src/global_learner.cpp:303`；栈空时返回 `found=false`，**内存与盘都不动**。
- 返回 `huixin::UndoResult`（`src/global_learner.h:78`）：`found / pattern / target /
  removed / w`；`removed=true` 表示回滚前这条本不存在、恢复时整条删掉，此时 `w=0`。
- 栈深上限 `kUndoDepth=32`（`src/global_learner.h:249`）；回滚后走 `requestWriteLocked()`，
  这是**节流写盘**，不是立即写——CLI 进程退出前必须调 `flush()`（声明在
  `src/global_learner.h:130`）才会落盘。
- `tools/settings.cpp:1120` `runLearn` 的分派链；`learnDrop`（约 `:886`）是写盘命令的样板，
  退出码 `kExitOk=0 / kExitFail=1 / kExitUsage=2 / kExitNotFound=4`（`:36-39`）。
- `usage()` 在 `tools/settings.cpp:2192` 起；`--selftest` 现在共 41 项（b48 第 40、b49 第 41）。

## 要做

1. `tools/settings.cpp` 加 `learnUndo(root, out, err)`：
   - `learner.undoLast()`；`found=false` → 只打印 `found=0`，退出码 4，**不调 flush**；
   - `found=true` → 先 `learner.flush()`，再打印一行：
     ```
     found=1	pattern=<串>	target=<词>	removed=<0|1>	w=<%.4f>
     ```
     退出码 0。`removed=1` 时 `w=0.0000`。
2. `runLearn` 接 `undo`：`argc` 必须是 3，否则 `usage` + `kExitUsage`。
3. `usage()` 补一行 `learn undo（回滚最近一条学习，栈空退出码 4）`，并说明它是写盘命令。
4. `--selftest` 第 42 项（若 b50 先落地占了 42，则顺延为 43 并在文档写明实际编号）：
   临时根先造一条选择权重，调 `learnUndo` 断言 `found=1`、`removed` 与夹具相符；
   再调一次直到栈空断言退出码 4；最后重新 `reload()` 后 `listEntries()` 与预期一致，
   证明 flush 真的落盘。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/global_learner.*`、`src/huixin.cpp`、`tools/replay.cpp`、`CMakeLists.txt`、
  `data/`、`assets/`；只动 `tools/settings.cpp`、`VERSION`、验收文档。
- 不改 `list/drop/export/import/reset/doctor/explain/stats` 现有输出与退出码。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/settings.cpp` 的 `learn undo` 与自检项；`VERSION` 第三位 +1。
- `docs/verification/b51.md`，必须有 `## 3. 原始输出`：
  - 空栈、回滚一条选择、回滚一条抑制三种情形的原始输出与 `echo $?`；
  - 回滚前后 `weights.tsv` 的 `sha256sum` 两行（或被删行确实消失的 `learn list` 前后对照）；
  - `./build/huixin-settings --selftest` 末尾 `total=` 行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的包名一行；
  - `## 4. 结论` 逐条打勾。

## 预算

最多 5 轮，构建最多 3 次。第 2 轮结束前三种情形都能跑通；到预算还没做完就停，
把现状写进验收文档。
