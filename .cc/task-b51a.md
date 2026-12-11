# 任务：撤销栈持久化——`learning/undo.tsv`（task-b51a，Refs #384）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: no

## 背景

`learn undo` 原来那单（b51）判死只有一个原因：`GlobalLearner::history_` 只在实例内存里，
`reload()` 末尾 `history_.clear()`，而 `huixin-settings` 每次都是新进程，栈必然是空的。
判死记录与复现输出见 `docs/verification/b51-verdict.md`。

本单只做引擎侧：把撤销快照持久化到 `learning/undo.tsv`，让新实例能接着回滚，并让
`learn drop` / `learn doctor --fix` 删掉的行也留下快照。CLI 与自检留给 b51b，本单不碰
`tools/settings.cpp`。

## 已核实事实

- `Snapshot`（`src/global_learner.h:222`）字段 `key / pattern / target / existed / entry /
  hadSuppress / suppress`，注释写着「只放内存，不落盘」。
- `Entry`（`src/global_learner.h:202`）落盘 9 列：`pattern target w nEff sessions first last
  source picks`（`snapshotLocked()`，`src/global_learner.cpp:1194`）；`decayedAt` /
  `lastSession` / `hasSession` 不落盘。`first/last` 用 `formatIso()` 写、`parseIso()` 读
  （同文件 `:29`、`:38`）。
- `pushSnapshotLocked()`（`src/global_learner.cpp:280`）四处调用：`unlearn` `:543`、
  `noteSelection` `:598`、`noteAssembly` `:650`、`endSession` `:704`；`undoLast()` `:303` 弹栈；
  栈深 `kUndoDepth=32`（`global_learner.h:249`）。
- `entryKey()`（`src/global_learner.cpp:86`）= `stripKeySeparators(pattern) + '\t' + target`，
  含制表符，不能直接当一个 TSV 字段存——落盘只存 `pattern` 与 `target`，读回时重算 key。
- `reload()` 在 `src/global_learner.cpp:1121` 清空 `history_`（注释「读盘等于换了整张表」）。
- 写盘：`writeNow()` `:1275` → `writeFile()` 用 `<path>.tmp` 写完再 rename；
  `requestWriteLocked()` `:1332` 只置 `dirty_`；`flush()` `:334` 等到 `!dirty_ && !writing_`
  才返回，且「一条都没学到、没落过盘」时直接返回、不建文件。
- `dropEntry()` `:395` 直接删，不压栈；`clear()` `:176` 清表并删 `weights.tsv` 与 `.tmp`；
  `load()`（导入）整表合并。
- 探针 `tools/undo_probe.cpp` 现有 9 条，`total=9 pass=9 fail=0`；`--selftest` 现在 42 项。

## 要做

1. 撤销栈持久化（只改 `src/global_learner.{h,cpp}`）：
   - 新文件 `<learning>/undo.tsv`，与 `weights.tsv` 同目录；每条快照三行（`\t` 分隔，
     一行一条，行首是标记）：
     ```
     H	<existed 0|1>	<hadSuppress 0|1>	<pattern>	<target>
     P	<pattern>	<target>	<w 四位小数>	<nEff>	<sessions>	<first ISO>	<last ISO>	<source>	<picks>
     S	<同 P 的 9 列>
     ```
     `P` 只在 `existed=1` 时出现，`S` 只在 `hadSuppress=1` 时出现；读回时
     `key = entryKey(pattern, target)`。
   - 写入与 `weights.tsv` 同一条原子路径：先写 `undo.tsv.tmp` 再 rename，然后写
     `weights.tsv`。写失败沿用现有做法（忽略返回值、不重试），**不要**因 journal 写失败
     重新置 `dirty_`：`flush()` 以 `!dirty_` 为完成条件，重新置位会永远等不到。
     栈超过 32 条丢最旧的。
   - 栈空且没有正/抑制条目、盘上也没有 `weights.tsv` 时，不创建 `undo.tsv`（沿用 `flush()`
     现在的早退条件）。
   - `reload()` 读完 `weights.tsv` 后载入 `undo.tsv`（替换 `history_.clear()`），保持原顺序、
     最多 32 条；`H`/`P`/`S` 缺字段、数值不合法、最后一行被截断，丢掉这一条及之后的尾部，
     不报错，也不影响 `weights.tsv` 的读取。
   - `clear()` 同时删 `undo.tsv` 与 `undo.tsv.tmp`；`load()`（导入）清空撤销栈（导入的值不该
     被导入前的快照顶掉）。
   - `dropEntry()` 在真正删之前 `pushSnapshotLocked()`，删不到时不留快照。
2. 新增只读访问器 `std::size_t historySize() const`（探针断言栈深用）。
3. `tools/undo_probe.cpp` 追加用例，原有 9 条一个字不改：
   - 跨实例回滚选择：实例 A 学一条 + `flush()` 后析构；实例 B 上 `undoLast()` →
     `found=1 removed=1`，`size()==0`；
   - 跨实例恢复旧值：同一 `(pattern,target)` 连学两次再 `flush()`，B 上 `undoLast()` →
     `found=1 removed=0`，`w` 等于第一次的值（四位内）；
   - 跨实例回滚抑制：A 上 `unlearn()` + `flush()`，B 上 `undoLast()` → `found=1`，
     抑制消失、正向条目回来；
   - 栈深：33 次改动 + `flush()`，B 上连撤，恰好 32 次 `found=1`、第 33 次 `found=0`；
   - 截断容错：把 `undo.tsv` 最后一行截掉一半，新实例仍能回滚前面完整快照。
4. `VERSION` 第三位 +1（开工时读 `origin/main` 的实际值）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/global_learner.{h,cpp}`、`tools/undo_probe.cpp`、`VERSION`、
  `docs/verification/b51a.md`。
- 不碰 `tools/settings.cpp`、`src/huixin.cpp`、`CMakeLists.txt`、`data/`、`assets/`。
- 不改 `weights.tsv` 的列与语义、不改衰减/打分/候选逻辑、不改 `undoLast()` 的返回值语义。
- 不把撤销快照塞进 `weights.tsv`，不改 `learn list/export/stats` 的输出。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- 引擎持久化、`historySize()`、5 条新探针用例。
- `docs/verification/b51a.md`，必须有 `## 3. 原始输出`：
  - `./build/huixin-undo-probe` 新用例逐行输出与末行 `total=`；
  - 一次跨实例回滚前后 `undo.tsv`、`weights.tsv` 的 `cat` 原文与 `sha256sum` 两行；
  - `./build/huixin-settings --selftest` 末行（应仍 `total=42 pass=42 fail=0`）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的包名一行；
  - `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full
    --weights-dir build/m9-weights` 的 `commits=` 行，与开工基线逐项相同
    （权重目录不存在先 `./build/huixin-import --from ~/.local/share/qingjian/learning
    --to build/m9-weights`）。
- `## 4. 结论` 逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可。**

## 预算

最多 20 轮，构建最多 3 次。第 6 轮前 `undo.tsv` 要能写能读、跨实例回滚在探针里绿；
第 12 轮前 5 条新用例全绿；到预算只交判死说明（写清卡在哪一条），不硬撑。
