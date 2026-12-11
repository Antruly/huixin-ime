# 任务：`learn drop` 也能回滚——unlearn 路径先压栈（task-b51c，Refs #396）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: no

## 背景

b51a（#394）把撤销栈落到 `learning/undo.tsv`，但压栈只加在 `dropEntry()` 里。
`learn drop` 走的是 `tools/settings.cpp` 里的 `learnDrop()`，它调 `GlobalLearner::undo()`，
这条路径删词不留快照：实测删完盘上只有 0 字节的 `weights.tsv`，`undo.tsv` 根本没生成。
b51b 的 `learn undo` 因此回滚不到手动删掉的词。

## 已核实事实

- `learnDrop()`（`tools/settings.cpp:921`）在 `:932` 调 `learner.undo(pattern, target)`；
  `runLearn` 的 `drop` 分派在 `:1339`。`doctor --fix` 走的是 `learner.dropEntry(...)`
  （`tools/settings.cpp:1182`），那条已经在 b51a 里压栈。
- `GlobalLearner::undo()`（`src/global_learner.cpp:359`）：先 `suppress_.erase(key)`，
  再查 `entries_`，命中就 `entries_.erase(iter)` 并 `rebuildIndexLocked()`；
  两个改动分支都没有 `pushSnapshotLocked()`。
- `dropEntry()` 在 `src/global_learner.cpp:401`，erase 前 `pushSnapshotLocked()`（`:413`）。
- `undoLast()` 在 `:309`，从 `history_.back()` 恢复；`Snapshot` 同时带
  `existed/entry` 与 `hadSuppress/suppress`（`src/global_learner.h:230` 起），一次快照能覆盖
  「正权重 + 抑制都在」的情况。
- `undo.tsv` 的格式与读写见 `docs/verification/b51a.md` §1.1–1.3，本单**不改**它。
- 探针基线（merged main `89a8f3f`）：`huixin-undo-probe` 末行 `total=14 pass=14 fail=0`；
  `huixin-settings --selftest` 末行 `total=43 pass=43 fail=0`，第 19 项是
  「learn drop 后少一条，再删同一条返回 4」。
- `docs/verification/b51a.md:58` 写「`learn drop` / `doctor --fix` 删掉的行因此也能回滚」，
  按上面实测，前半句不成立。

## 要做

1. `GlobalLearner::undo()`：在**动表之前**压一次快照。
   - 先算 `key = entryKey(pattern, target)`，再 `pushSnapshotLocked(key, pattern, target)`；
   - 只有抑制、没有正权重时也压（否则 CLI 删抑制同样撤不回）；
   - 两者都没有时保持原行为：不压栈、返回 false、不写盘；
   - 不改返回值语义，不改落盘时机（仍然等这一次写完再返回）。
2. `tools/undo_probe.cpp` 追加两条，原有 14 条一个字不改：
   - `unlearn_drop`：A 上 `noteSelection` 学一条、`undo()` 删掉、`flush()`，析构；
     B 上新实例 `undoLast()` → `found=1 removed=0`，权重回到删前；
   - `unlearn_suppress`：A 上 `unlearn()` 造抑制、`undo()` 删掉、`flush()`，析构；
     B 上新实例 `undoLast()` → `found=1`，抑制回来、正向条目不变。
3. 改 `docs/verification/b51a.md` §1.4 第 58 行：写成「`doctor --fix` 走 `dropEntry()`，删前压栈；
   `learn drop` 走 `undo()`，那条由 b51c 补」，别留「learn drop 已经能回滚」的说法。
4. `VERSION` 第三位 +1（开工时读 `origin/main` 的实际值）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/global_learner.cpp`、`tools/undo_probe.cpp`、`docs/verification/b51a.md`、
  `docs/verification/b51c.md`、`VERSION`。
- 不碰 `tools/settings.cpp`（CLI 是 b51b 的范围）、`src/global_learner.h`（若确实要改访问器，
  先停下来写判死说明）、`CMakeLists.txt`、`data/`、`assets/`。
- 不改 `undo.tsv` 的格式、不改 `undoLast()` 的返回值语义、不改 `learn drop` 的输出与退出码。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `undo()` 压栈 + 2 条新探针用例。
- `docs/verification/b51c.md`，必须有 `## 3. 原始输出`：
  - `./build/huixin-undo-probe` 全量输出与末行 `total=`；
  - 一次跨实例夹具：A 删完并 flush 后 `cat` `undo.tsv` / `weights.tsv` 与 `sha256sum`，
    B 上 `undoLast()` 后同样两份的原文与哈希；
  - `./build/huixin-learn-probe`、`./build/huixin-unlearn-probe` 的末行；
  - `./build/huixin-settings --selftest` 末行（应仍 `total=43 pass=43 fail=0`）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的包名；
  - `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full
    --weights-dir build/m9-weights` 的 `commits=` 行，与开工基线逐项相同。
- `## 4. 结论` 逐条核对 #396 的验收项。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可。**

## 预算

最多 20 轮，构建最多 3 次。第 6 轮前两条新用例在探针里绿；第 12 轮前文档落地；
到预算只交判死说明（写清卡在哪一条），不硬撑。
