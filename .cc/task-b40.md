# 任务：学习数据可查可删——`huixin-settings learn list` / `drop`（Closes #322）

## 背景

PLAN §3.1 第 3 条要求学习数据「可逐条删」，现在只能手工编辑
`~/.local/share/huixin/learning/weights.tsv`：格式没写在任何用户能读到的地方，
删错一行还会打乱整表。`huixin-settings` 已经有 `phrase list|add|del` 与 `migrate`，
本单照同一个形状补上学习的查询与删除。

## 已核实事实

- `origin/main` = `dbaec9d`，`VERSION` = `0.2.16`。
- `tools/settings.cpp`：退出码常量 `kExitOk=0`、`kExitFail=1`、`kExitUsage=2`（第 33–35 行）；
  issue #322 第 2 条另要「`learn drop` 找不到返回 `4`」，本轮按 issue 加一个
  `kExitNotFound=4`，只给这一处用；
  自检入口 `selftest()`（第 735 行，用 `mkdtemp` 造临时目录）；`usage()`（第 1072 行）；
  子命令分派在 `main()`（第 1120 行）；同形状的样例是 `runPhrase()`（第 1086 行）。
- 学习数据路径：`GlobalLearner::configFromEnv()`（`src/global_learner.cpp:120`）——
  `XDG_DATA_HOME/huixin` 或 `HOME/.local/share/huixin`，权重文件是
  `<数据根>/learning/weights.tsv`（第 136 行）；开关只认 `HUIXIN_LEARN=1`（第 115 行）。
- `GlobalLearner` 现成的只读接口：`find(pattern,target)`、`targets(pattern)`、`size()`、
  `suppression()`；删除接口 `undo(pattern,target)`（整条删正向并连抑制一起撤）。
  **缺一个「列出全部条目」的接口。**
- `LearnedRecord`（`src/global_learner.h`）字段：`pattern/target/w/nEff/sessions/first/last/source`，
  正好够打印一行。
- 现有自检共 16 条（`harness.check` 出现 16 次），末行 `total=<n> pass=<n> fail=<n>`。
  `check-deb` 只核对打包清单，`check-delivery` 只查 VERSION 与 CMake 注册，都不跑自检，
  所以新断言要在验收文档里自己贴末行；已有 16 条一行不改。

## 要做

1. **只读列全表**（`src/global_learner.{h,cpp}`）：
   `std::vector<LearnedRecord> listEntries() const;` 按 `w` 降序，同 `w` 按
   `pattern`、`target` 字典序；不加锁以外的副作用，不刷盘，不改 `entries_`。
2. **`learn list [--limit N]`**（`tools/settings.cpp`，接在 `runPhrase()` 旁边）：
   每行 `pattern<TAB>target<TAB>w<TAB>nEff<TAB>sessions<TAB>source`，`w` 保留 4 位小数；
   末行 `total=<n>`（`total` 是过滤前的条数）；`--limit` 缺省全部，`0` 或非法值走 `kExitUsage`。
   开学习读盘：`LearnConfig` 的 `enabled=true` 构造才读盘——构造函数的 `setEnabled(true)`
   （`src/global_learner.cpp:143`）会 `create_directories` 并 `startThread`，
   线程只在 `dirty_` 为真时写盘，所以只读命令不会改 `weights.tsv`；
   验收文档里要贴 `learn list` 前后 `stat -c %Y` 相同的证据。
3. **`learn drop <pattern> <target>`**：调 `GlobalLearner::undo()`，打印 `removed=<0|1>`；
   删到返回 `kExitOk`（0），**没这条返回 `4`**（issue #322 第 2 条明写「找不到返回 4」），
   参数个数不对返回 `kExitUsage`（2）。`4` 只给 `learn drop` 找不到条目用，不要扩散到
   别的子命令；`tools/settings.cpp` 头部的退出码注释、`usage()` 与验收文档 §4 都要写清
   0 / 2 / 4 的分工（旧的 1 仍表示取值或 IO 失败，不受影响）。
4. **`--selftest` 增三条**（不动旧 16 条）：临时目录里空表 `learn list` 打出 `total=0` 且退出码 0；
   写两条（不同 `w`）后 `learn list` 顺序按 `w` 降序；`learn drop` 之后 `learn list` 少一条、
   再删同一条返回 `4`（不是 1）。
5. **`usage()` 补三行**：`learn list [--limit N]`、`learn drop <缩写> <词>`，并说明只读/写盘差别。
6. `VERSION` 第三位 +1：按开工时 `origin/main` 上的值加一（写单时 `0.2.16`；
   若期间别的单先合入，按实际值递增，不许写更小的数）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `weights.tsv` 的列序与格式、不改权重计算、不改门控/半衰期/上限。
- 不改 `phrase` 子命令的输出与退出码；不删旧自检条目。
- 不做 GUI、不读写 `~/.config/fcitx5/`、不在 `keyEvent` 里做文件 IO。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/global_learner.{h,cpp}` 的 `listEntries()`、`tools/settings.cpp` 的 `learn` 子命令与
  三条自检、`VERSION`。
- `docs/verification/b40.md`，必须有 `## 3. 原始输出`：
  - 临时数据根里 `huixin-settings learn list`（空表）、写两条后 `learn list`、
    `learn drop` 后 `learn list`、再 drop 同一条的退出码（必须是 `4`）；
  - `huixin-settings --selftest` 的末行 `total=/pass=/fail=`（含新增三条）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条写：三条新断言是否全过、列序与格式、空表退出码 0 与缺条目退出码 4。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 80 轮，构建最多 4 次。第 40 轮之前 `huixin-settings learn list` 必须能对空表打出
`total=0`；做不到就停下，把卡点（读盘开关、构造参数、路径算法）写进验收文档。
