# 任务：学习回滚入口——`settings learn undo`（task-b51b，Closes #384）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b51a 把撤销栈落到了 `learning/undo.tsv`，新进程 `reload()` 能载回，`undoLast()` 在新实例里
才第一次真的能回滚。本单只接命令行与自检，不碰引擎实现。

## 已核实事实

- b51a 合入后：`GlobalLearner::undoLast()`（`src/global_learner.cpp:303`）在新实例上可用，
  `historySize()` 可查栈深；`flush()`（`:334`）等到写完才返回，`undoLast()` 只
  `requestWriteLocked()`，CLI 必须自己 `flush()`。
- 写盘命令样板 `learnDrop` 在 `tools/settings.cpp:921`；`runLearn` 在 `:1259`，`drop` 分派在
  `:1313`；`usage()` 在 `:2500`；`--selftest` 现在 42 项，最后一项是 `learn stats 总览与只读`。
- 退出码 `kExitOk=0 / kExitFail=1 / kExitUsage=2 / kExitNotFound=4`（`tools/settings.cpp:36-39`）。
- 原单判死原因与复现输出见 `docs/verification/b51-verdict.md`；持久化设计见 `docs/verification/b51a.md`。

## 要做

1. `tools/settings.cpp` 加 `learnUndo(root, out, err)`：
   - 用与 `learnDrop` 相同的方式按 `root` 造 `GlobalLearner`（`enabled=true`）；
   - `learner.undoLast()`：`found=false` → 只打印 `found=0`，退出码 4，**不** `flush()`；
   - `found=true` → 先 `learner.flush()`，再打印一行
     ```
     found=1	pattern=<串>	target=<词>	removed=<0|1>	w=<%.4f>
     ```
     退出码 0；`removed=1` 时 `w=0.0000`。
2. `runLearn` 接 `undo`：`argc` 必须是 3，否则 `usage` + `kExitUsage`。
3. `usage()` 补一行 `learn undo（回滚最近一条学习，栈空退出码 4）`，并说明它是写盘命令。
4. `--selftest` 追一项（接在现有最后一项之后，实际编号以开工时代码里的 `harness.check`
   顺序为准，当前是第 42 项之后）：
   - 临时根用实例 A 造一条选择并 `flush()`，析构；
   - 新实例 B（模拟 CLI 的新进程）调 `learnUndo`，断言 `found=1 removed=1`、退出码 0；
   - B `reload()` 后 `listEntries()` 为空；再调 `learnUndo` 断言 `found=0`、退出码 4。
5. `VERSION` 第三位 +1（开工时读 `origin/main` 的实际值）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `tools/settings.cpp`、`VERSION`、`docs/verification/b51b.md`。
- 不碰 `src/`、`CMakeLists.txt`、`data/`、`assets/`。
- 不改 `list/drop/export/import/reset/doctor/explain/stats/prune` 的现有输出与退出码。
- 不改 `undoLast()` / `undo.tsv` 的格式（那是 b51a 的范围）。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/settings.cpp` 的 `learn undo`、usage 行与自检项。
- `docs/verification/b51b.md`，必须有 `## 3. 原始输出`：
  - 临时数据根上「空栈 → 回滚一条选择 → 再回滚」三次调用的原始输出与 `echo $?`；
  - 回滚前后 `weights.tsv` 与 `undo.tsv` 的 `sha256sum`；
  - `./build/huixin-settings --selftest` 末行 `total=`；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的包名一行；
  - `./build/huixin-undo-probe` 末行（b51a 的用例必须仍然全绿）。
- `## 4. 结论` 逐条核对 #384 的三条验收。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可。**

## 预算

最多 20 轮，构建最多 3 次。第 4 轮前三种情形要能跑；第 10 轮前自检项落地；到预算只交
判死说明，不硬撑。
