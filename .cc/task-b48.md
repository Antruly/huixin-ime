# 任务：学习数据体检命令（task-b48，Closes #371）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

学习表是用户唯一能查的数据。现在只有 `learn list` 全量列表，「为什么这个词老在第一」「为什么删了它还在」
只能靠肉眼扫表。三种病态占多数：同串多个目标权重极近、同串目标数被上限截断、同一 (串, 词) 正权重与抑制并存。

## 已核实事实

- `tools/settings.cpp:993` `runLearn` 认 `list|drop|export|import|reset`；`learnList`（`tools/settings.cpp:819`）
  输出 `pattern target w nEff sessions source` 加末行 `total=`，只读不写盘。
- `src/global_learner.cpp:963` `reload()` 已跳过坏行并 `badLines_ = bad`（声明在 `src/global_learner.h:264`），
  但**没有公开访问器**；抑制表 `suppress_` 与 `entries_` 分开存，`listEntries()`
  （`src/global_learner.cpp:931`）只导 `entries_` 且跳过 `w<=0`，所以抑制条目在 CLI 里看不见。
- 权重文件列数 `kColumns=8` / `kColumnsWithPicks=9`（`src/global_learner.cpp:26`），
  `fields[2]=w`、`fields[7]=source`；抑制来源由 `isSuppressSource()` 判定，地板 `kSuppressFloor=0.01`
  （`src/global_learner.h:177`）。
- 每串目标上限 `LearnConfig::maxTargetsPerPattern = 8`（`src/global_learner.h:39`）。
- `--selftest` 在 `tools/settings.cpp:1165`，临时目录建数据根，已覆盖 config / phrase / learn 的若干路径。

## 要做

1. `GlobalLearner` 加两个只读方法：抑制表快照（`pattern,target,w,source`）与坏行计数。加载与写盘语义不变。
2. `tools/settings.cpp` 加 `learn doctor [--fix] [--limit N]`（默认 10），四档统计：
   - `conflict=`：同 pattern 下权重最高两条之差 ≤ 0.05；
   - `truncated=`：同 pattern 目标数 > `maxTargetsPerPattern`；
   - `mixed=`：同 (pattern, target) 正权重与抑制并存；
   - `bad=`：加载时跳过的坏行数。
3. 每档最多列 `--limit` 条明细，字段 `pattern target w source`，档与档之间不混排。
4. `--fix`：每档只删该档权重最低的一条（`mixed` 删抑制那条），立即落盘，输出 `fixed=<n>`；
   没有问题时 `fixed=0` 且退出码 0。不许批量清空、不许顺手改权重、不许改文件格式。
5. `--selftest` 追加：造三档各一条 fixture，断言四个计数；`--fix` 之后复查三档归零。
6. `VERSION` 第三位 +1（开工时 `origin/main` 是 `0.2.28` → `0.2.29`；若已被别人抬高，按 `origin/main` 实际值 +1）。
7. usage 文本补 `learn doctor` 与 `--fix` 语义（含「每档只删一条」）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改排序打分、不改候选生成、不改 `tools/replay.cpp`、不改文档吞掉口径。
- 不动用户真实数据目录（只碰临时数据根；`--fix` 的演示必须在临时目录里做）。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/global_learner.{h,cpp}` 的两个只读访问器 + `tools/settings.cpp` 的 `learn doctor`。
- `docs/verification/b48.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-settings --selftest` 的完整输出与 `echo $?`；
  - 临时数据根上三次 `learn doctor`：干净表（四档全 0）、三档各一条、`--fix` 之后复查；
  - 一份抑制条目的 `learn doctor` 明细（证明抑制表可见）。
- `## 4. 结论` 一节逐条核对上面七条要求。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 24 轮，构建最多 3 次。第 6 轮前访问器与命令骨架要能跑，第 15 轮前 `docs/verification/b48.md`
要有骨架与第一段原始输出；到 24 轮只交判死说明（写清差哪一条、卡在哪一行）。
