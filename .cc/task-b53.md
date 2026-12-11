# 任务：撤销栈查看——`settings learn history`（task-b53，Closes #395）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b51a 把撤销栈落到了 `learning/undo.tsv`，b51b 接上了 `learn undo`。现在用户只能盲着按
`learn undo`：不知道栈里还有几条、下一条会改动哪条学习、会不会把词整个删掉。本单只加一个
只读清单命令与引擎侧只读访问器，不改回滚与落盘语义。

## 已核实事实

- 撤销栈是 `GlobalLearner::history_`（`src/global_learner.h:284`），`std::deque<Snapshot>`，
  压栈时超过 `kUndoDepth=32`（`:266`）丢最旧的；`undoLast()` 从尾部弹（`src/global_learner.cpp:309`），
  所以**栈顶 = 下一次 undo 会回滚的那条**。
- `Snapshot`（`src/global_learner.h:231`）是私有结构：`pattern`/`target`/`existed`/`entry`/
  `hadSuppress`/`suppress`。`Entry`（`:211`）里有 `w`，抑制条目的 `w` 就是当前抑制权重。
- 现在对外只有 `historySize()`（`src/global_learner.h:147`，`src/global_learner.cpp:916`）。
- 只读命令样板 `learnList`（`tools/settings.cpp` 借用 `listEntries()`）只构造 `GlobalLearner`
  读盘、打印、返回，不 `flush()`；`learnDrop` 开头在 `:921`；`runLearn` 在 `:1290`；
  `usage()` 在 `:2641`，`learn list` 行在 `:2653`。
- 退出码 `kExitOk=0 / kExitFail=1 / kExitUsage=2 / kExitNotFound=4`（`tools/settings.cpp:39` 起）。
- `--selftest` 当前项数以开工时代码里的 `harness.check` 顺序为准（b51b 合并后应再 +1），
  新项接在最后一项之后。
- `undo.tsv` 的 `H`/`P`/`S` 三行格式、写盘顺序、`flush()` 语义见 `docs/verification/b51a.md`，
  本单不改。

## 要做

1. `src/global_learner.h` 在 `UndoResult` 之后加公开只读结构：
   ```cpp
   /// 撤销栈里的一条，只读快照；字段与 undo.tsv 的 H/P/S 对应。
   struct UndoPreview {
       std::string pattern;
       std::string target;
       bool existed = false;
       double w = 0.0;
       bool hadSuppress = false;
       double suppressW = 0.0;
   };
   ```
2. `GlobalLearner` 加 `std::vector<UndoPreview> undoHistory(std::size_t limit) const;`：
   - 加锁复制；顺序是**回滚顺序**，即栈顶（下一次 undo 的对象）在前；
   - `limit==0` 返回空；`limit` 大于栈深就全给，最多 32 条；
   - `existed==false` 时 `w` 给 0，`hadSuppress==false` 时 `suppressW` 给 0；
   - 只读：不 `requestWrite`、不置 `dirty_`、不碰文件；`enabled_==false` 返回空。
3. `tools/settings.cpp` 加 `int learnHistory(const std::string &root, std::size_t limit, std::ostream &out)`：
   - 先打印 `depth=<n>`（n 是 `historySize()`，不截断）；
   - 再按回滚顺序打印 `limit` 条，第 1 条是下一次 undo 的对象：
     `#<k> pattern=<串> target=<词> existed=<0|1> w=<%.4f> suppress=<0|1> s_w=<%.4f>`；
   - 空栈只打印 `depth=0`，退出码 0；
   - 全程只读，不 `flush()`。
4. `runLearn` 接 `history`：只接受可选 `--limit N`，N 必须是 `0..32` 的十进制整数，
   其它参数/非法值 → `usage` + `kExitUsage`；缺省 `limit=10`。
5. `usage()` 补一行 `learn history [--limit N]（看撤销栈，只读；第 1 条是下一次 undo 的对象）`。
6. `--selftest` 追一项（编号以开工时最后一项为准）：
   - 临时根：实例 A 学两条选择（不同 pattern）并 `flush()`，析构；
   - 新实例 B `undoHistory(1)`：断言 depth=2、返回 1 条、`pattern/target` 等于 A 的最后一条、
     `existed=1`、`w>0`；
   - B 再 `undoHistory(0)` 断言空；`undoHistory(99)` 断言两条；
   - 断言命令前后 `weights.tsv` 与 `undo.tsv` 的字节内容不变（B 不 flush 也不写盘）。
7. `VERSION` 第三位 +1（开工时读 `origin/main` 的实际值，只动第三位）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/global_learner.{h,cpp}`、`tools/settings.cpp`、`VERSION`、`docs/verification/b53.md`。
- 不碰 `src/huixin.cpp`、`data/`、`assets/`、`CMakeLists.txt`。
- 不改 `undoLast()`、`undo.tsv`、`weights.tsv` 的格式与语义；不改 `learn list/drop/undo/stats/
  doctor/explain/export/import/reset/prune` 的现有输出与退出码。
- 新增访问器不许被 `history` 名字外的其它成员遮蔽；不许把 `Snapshot` 本身放进头文件公开。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/global_learner.{h,cpp}` 的 `UndoPreview` / `undoHistory()`。
- `tools/settings.cpp` 的 `learn history`、usage 行与自检项。
- `docs/verification/b53.md`，必须有 `## 3. 原始输出`：
  - 临时数据根上「空栈 `depth=0` → 学两条 → 新进程 `learn history`、`--limit 1`、`--limit 0`、
    `--limit 99` → 非法 `--limit` 的 `$?`」原始输出；
  - 命令前后 `weights.tsv` 与 `undo.tsv` 的 `sha256sum`（必须相同）；
  - `./build/huixin-settings --selftest` 末行 `total=`；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的包名一行；
  - `./build/huixin-undo-probe` 末行 `total=14 pass=14 fail=0`；
  - `./build/huixin-replay` 的 `commits/top1/top3/mrr/avg_rank/miss` 一行，与开工基线逐项相同。
- `## 4. 结论` 逐条核对 #395 的验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可。**

## 预算

最多 20 轮，构建最多 3 次。第 6 轮前引擎访问器与自检要能跑；第 12 轮前 `learn history`
四种参数形态全部落地；到预算只交判死说明，不硬撑。
