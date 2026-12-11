# 任务：学习记录解释——`settings learn explain`（task-b49，Closes #376）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。

## 背景

`learn list` 只导正向表，`learn doctor` 只看四类病态。用户最常问的三件事没出口：
「为什么这个词排第一」「我删过的词怎么又冒出来」「它到底学到没有、什么时候学的」。
抑制表整表不可见，时间戳也不在 `list` 里。本单加一条只读子命令，把「这一串/这一对
到底学进了什么」一次说清。

## 已核实事实

- `tools/settings.cpp:820` `learnList()`：输出 `pattern target w nEff sessions source`，
  末尾 `total=<n>`；只读，不写盘。`--limit` 只认正整数。
- `tools/settings.cpp:1011` `learnDoctor()`：已经在用 `listEntries()`、
  `listSuppressions()`、`badLineCount()`，四档计数写法可照抄。
- `src/global_learner.h:151` `listEntries()` 按 w 降序；`:155` `listSuppressions()`；
  `:158` `badLineCount()`；`:149` `find(p,t)` 返回 `std::optional<LearnedRecord>`；
  `suppression(p,t)` 返回**已按半衰期衰减到此刻**的抑制强度 `[0,1]`，没有返回 0。
- `LearnedRecord` 字段：`pattern target w nEff sessions first last source`
  （`src/global_learner.h:59`）。
- 退出码：`kExitOk=0` `kExitFail=1` `kExitUsage=2` `kExitNotFound=4`
  （`tools/settings.cpp:37`）。
- CLI 分发在 `tools/settings.cpp:1140`–`1220`（`learn list/drop/export/import/doctor/reset`），
  usage 文本在 `tools/settings.cpp:2195`。
- `--selftest` 当前 40 项，第 40 项是 `learn doctor 四档与 --fix`
  （`tools/settings.cpp:2126`）。
- 正向表里 `w > 0` 的条目才进 `listEntries()`，所以「在 `learn list` 里可见」等价于
  `find()` 有值且 `w > 0`。

## 要做

1. 新增子命令 `huixin-settings learn explain <缩写> [<词>]`，只读。数据根沿用
   `huixin::GlobalLearner::configFromEnv().dir`（`tools/settings.cpp:1126`，即
   `XDG_DATA_HOME` 或 `~/.local/share` 再拼 `huixin`），不新增 `--root` 参数。
2. 只给缩写时：先列该串 `listEntries()` 的全部条目（字段顺序 `pattern target w nEff
   sessions first last source`，`w` 用 `%.4f`），再列该串 `listSuppressions()` 的全部条目
   （同字段，`w` 是衰减到此刻的抑制强度，取 `suppression()`），最后一行
   `positive=<n> suppress=<n> truncated=<0|1>`；`truncated=1` 当正向条数 >
   `config.maxTargetsPerPattern`。
3. 给词时：输出该对的正向记录（没有就 `positive=none`）、
   `suppress=<%.4f>`（衰减到此刻）、`listed=<yes|no>`（w>0 且在 `listEntries()` 里）。
4. 两张表都查不到（缩写无正向也无抑制，或给出的词对既无正向也无抑制）→ 退出码 4，
   stdout 只允许一行 `not-found`。
5. `--selftest` 追加第 41 项：临时数据根里造 1 条正向 + 1 条抑制，断言三条调用
   （只缩写 / 带词 / 不存在）的退出码与关键行，且调用前后 `weights.tsv` 的 sha256 相同。
6. `usage()` 增补 `learn explain <缩写> [<词>]（查不到时退出码 4，只读）` 一行。
7. `VERSION` 第三位 +1（开工时读 `origin/main` 的实际值，不照抄任务单）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `tools/settings.cpp`、`VERSION`、`docs/verification/b49.md`。
- 不许改 `GlobalLearner` 的加载语义、衰减公式、写盘逻辑；不许在 explain 里写盘。
- 不许把 `learn list` / `learn doctor` 的现有输出格式动一个字。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/settings.cpp`：`learn explain` 分发、实现、usage 一行、selftest 第 41 项。
- `docs/verification/b49.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 临时数据根 `learn list` 的 sha256（调用前三态各一次）；
  - 三条 `learn explain` 的原始输出（只缩写 / 带词 / 不存在，含退出码）；
  - 调用后 `learn list` 的 sha256（与调用前逐字节相同）；
  - `./build/huixin-settings --selftest` 的末尾 5 行（`pass=41 fail=0`）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 3 次。第 20 轮之前 `learn explain` 的三态输出必须落地，
否则先写验收文档记录现状再停。
