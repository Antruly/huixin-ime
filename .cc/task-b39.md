# 任务：撤销最近一条学习——`Ctrl+Shift+Z` 回到上一次权重（Closes #321）

## 背景

PLAN §3.1 第 3 条写的是「可撤销：`Ctrl+Shift+Z` 撤销最近一条学习」。现在引擎里没有这个键，
也没有「回滚最后一次变更」的 API：`GlobalLearner::undo(pattern,target)` 是按对整条删除，
删掉会把先前累积的 `w` 一起丢掉——用户按一次撤销，结果把更早学到的那几次也抹了。
本单补一个真正的「一步一回滚」。

## 已核实事实

- `origin/main` = `dbaec9d`（b37 任务单入库），`VERSION` = `0.2.16`。
- `GlobalLearner` 的三个写入点：`noteSelection()`（`src/global_learner.cpp:385`，弱选择，
  `w` 按 `1/sqrt(n)` 累加）、`noteAssembly()`（`:434`，拆字拼装强信号）、
  `endSession()`（`:478`，会话结算写强信号边）。三者都在 `mutex_` 内改 `entries_`。
- `undo(pattern,target)`（`:288`）整条删正向与抑制，`unlearn()`（`:330`）清零或写抑制。
  两者都不是「回滚一次变更」。
- 条目内部结构 `GlobalLearner::Entry`（`src/global_learner.h`，私有）字段：
  `pattern/target/source/w/nEff/sessions/first/last/decayedAt/picks/lastSession/hasSession`。
- 落盘：`snapshotLocked()` 造文本、`writeFile()` 原子写、`writeNow()` 立即写、
  `requestWriteLocked()` 置脏交后台线程（50 次 `noteCommit` 或退出时刷）。
- `Engine::keyEvent()` 在 `src/huixin.cpp:830`；现有 Ctrl 组合只有状态栏动作表，
  而 `Actions::shortcutAction()`（`src/actions.cpp:229`）第一行就把带 `Shift` 的键排除，
  所以这个键只能在 `keyEvent` 里单独判。
- 按键状态：`fcitx::Key::check(key)`、`key.states().test(fcitx::KeyState::Ctrl)`，
  `KeyState` 定义在 `Fcitx5/Utils/fcitx-utils/keysym.h`（`Ctrl`、`Alt`、`Super`）。
- 已有探针：`huixin-learn-probe`（`tools/learn_probe.cpp`）、`huixin-unlearn-probe`
  （`tools/unlearn_probe.cpp`），都用虚拟时钟与非用户目录缓冲；本单照它们的写法加
  `huixin-undo-probe`。

## 要做

1. **快照栈**（`src/global_learner.{h,cpp}`）：私有 `std::deque<Snapshot>`，上限 32。
   每次改表之前把「该 key 的旧状态」压栈：`noteSelection`、`noteAssembly`、`endSession`、
   `unlearn` 四处都入栈；旧状态记录 `existed`、`Entry` 全字段、以及抑制表侧的原值。
2. **`UndoResult undoLast()`**：弹栈恢复；条目原本不存在就删掉，存在就把 `Entry` 原样放回，
   抑制表同理。恢复后调 `requestWriteLocked()`。栈空返回 `found=false`，不做任何写入。
   返回值带 `pattern`、`target`、`removed`（原本不存在）、`w`（恢复后的权重）。
3. **按键**（`src/huixin.cpp` `keyEvent`）：同时按下 `Ctrl` 与 `Shift`、没有 `Alt`/`Super`、
   `FcitxKey_Z`（大小写都认）、缓冲为空、`loggable(inputContext)`、`learner_ && enabled()` 时：
   调一次 `undoLast()`；`found` 就 `filterAndAccept()` 并落一行 `FCITX_DEBUG`（串、目标、是否删除），
   不 found 就**不吞键**，交给应用。缓冲非空一律不拦。
4. **探针** `tools/undo_probe.cpp`（目标名 `huixin-undo-probe`，注册进 `CMakeLists.txt`），
   虚拟时钟、临时数据根，逐行打印 `undo: <说明> ok=<0|1>`，末行 `total=<n> pass=<n> fail=<n>`：
   1. 空表 `undoLast()` → `found=0`，且不建 `weights.tsv`；
   2. 同一对 `noteSelection` 两次后 `undoLast()` → `w` 精确回到第一次之后的值（`1e-9` 比较）；
   3. 再 `undoLast()` → 条目消失，`find()` 空；
   4. 再 `undoLast()` → `found=0`（栈空）；
   5. `noteAssembly()` 后 `undoLast()` → 条目消失；
   6. `unlearn()` 造出抑制后 `undoLast()` → 抑制回到未生成状态（`suppression()==0`）；
   7. 连续 40 次 `noteSelection` 后连按 33 次 `undoLast()` → 最多只回滚 32 步，第 33 次 `found=0`；
   8. 学习关闭（`enabled=false`）时 `undoLast()` → `found=0`、不写盘；
   9. `flush()` 后新建 `GlobalLearner` 读同一目录 → 条目与撤销后的内存一致。
5. `VERSION` 第三位 +1：按开工时 `origin/main` 上的值加一（写单时 `0.2.16`；
   若期间别的单先合入，按实际值递增，不许写更小的数）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不把撤销历史写盘、不改 `weights.tsv` 的行格式与列序、不动半衰期/门控/上限。
- 不改 `unlearn()`、`undo()` 的既有语义，不改候选上的 Delete 行为。
- 不给这个键加设置项，不做任何 UI 提示（提示就是打扰）。
- 不按键值特判整串；不改 `Actions` 表（带 Shift 的组合在那张表里永远不匹配）。
- 不用仓库外的一次性程序充当验收证据；所有数字必须来自 `./build/` 下的探针。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/global_learner.{h,cpp}` 的快照栈与 `undoLast()`、`src/huixin.cpp` 的按键分支、
  `tools/undo_probe.cpp` 与 `CMakeLists.txt` 注册、`VERSION`。
- `docs/verification/b39.md`，必须有 `## 3. 原始输出`：
  - `./build/huixin-undo-probe` 的逐行输出与 `total=` 末行；
  - `./build/huixin-learn-probe`、`./build/huixin-unlearn-probe` 的 `total=` 末行（回归）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条写：栈深、四处入栈点、按键判定条件、九条断言是否全过。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 90 轮，构建最多 4 次。第 40 轮之前 `huixin-undo-probe` 必须编译通过并打出第一行
`total=`；做不到就停下来，把卡在哪（栈没建、探针编不过、断言不符）写进验收文档。
