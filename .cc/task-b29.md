# 任务：Delete 撤销学习权重（b29 第 2 轮，Closes #280）

## 背景

第 1 轮（PR #282，分支 `task/task-b29-1210114004`，commit `8cbca48`）把撤销与抑制的主体做完了，
构建、探针、指标全过，但任务单 §3「防误触」整节没做，审查打回。
本轮只补这一节 + 两处格式瑕疵，已过的部分不重做。

## 已核实事实（2026-12-10 12:40，审查在 `8cbca48` 上复跑）

已落地且已复验：

- `SessionRanker::unlearn / suppressed / clearUnlearned` 与 `unlearned_` 标记（`src/session_rank.cpp:919-980`）。
- `rank()` 新增 `suppress` 项与 `kSuppressWeight = 0.35`（`src/session_rank.cpp:1022-1040`、`1114-1125`）；
  有抑制时不再退回基础序。
- `GlobalLearner::unlearn()`：有正向权重先删条目，然后无论哪种情况都写一条 `source=suppress`、权重 `0.30`
  的抑制；抑制按现有半衰期衰减，`suppression()` 只读内存；写盘走 `requestWriteLocked()` 的原有节流，
  `keyEvent` 里没有文件 IO。
- `Engine::keyEvent` 的 Delete 分支（`src/huixin.cpp:1015-1041`）：候选窗非空且拼音缓冲非空才吞键，
  作用于 `cursorIndex()`，无候选时原样交给应用。
- 探针 `huixin-unlearn-probe` 9/9；session 35/35、punct 75/75、retop 7/7、learn 13/13、
  selection 17/17、config 15/15、check-deb 30/30。
- replay（同一日志、`build/m9-weights`）：full `commits=2813 top1=0.974 top3=0.996 miss=18`；
  holdout `top1=0.881 top3=0.963`，与 `origin/main` `c3804a4` 基线同参数完全一致，无回归。

缺口：

- **没有任何防误触实现。** 全仓搜不到冷却或计数：`src/huixin.cpp:1015` 起的 Delete 分支直接调
  `session->unlearn(...)`；`SessionRanker` / `GlobalLearner` 没有时间戳也没有计数，
  按住或连按 Delete 可以一路撤下去。
- 探针 9 条断言没有一条覆盖这两个限制。
- 格式：`src/session_rank.cpp:670` 写成
  `}std::string candidateLabel(std::size_t index, std::string_view badge) {`，
  函数声明被拼在上一个函数的右花括号后面；`src/pinyin_core.cpp:1157-1158` 连续两个空行。

## 要做

1. **冷却与计数**（`PinyinSession`，`src/pinyin_core.cpp`）：
   - 用已有的 `SessionClock`，不要在 `Engine::keyEvent` 里直接取 `std::chrono::steady_clock::now()`，
     否则探针没法在不 sleep 的前提下推进时间。
   - `PinyinSession::unlearn()` 先判两道门：距上一次有效撤销不足 1 秒 → 不撤、返回 false；
     本次输入已撤满 3 个 → 不撤、返回 false。只有真撤下去的那次才刷新时间戳、加计数。
   - 复位：`resetSession()`，以及上屏 / 组句结束（`noteCommit` 那条路径）时把计数与时间戳清掉。
   - 冷却或超额时 `Engine` 仍然吞键（候选窗里把 Delete 交给应用会删掉应用里的字），
     但不调 `unlearn`、不 `updateUI`、不清 `halfPunctPending`。
     这个取舍写进验收文档，一句话说清理由。
2. **探针**：`huixin-unlearn-probe` 加 3 条，用现有 `VirtualClock` 推进时间，不许 sleep：
   - `unlearn: cooldown blocked=1 ok=1`：0.5 秒内第二次 Delete 不改变候选序；
   - `unlearn: cap blocked=1 used=3 ok=1`：同一串连撤 4 次，第 4 次无动作；
   - `unlearn: reset after_commit count=0 ok=1`：上屏一次后计数复位，可以再撤 3 个。
   原有 9 条断言必须仍全过，`total=12 pass=12 fail=0`。
3. **格式**：`candidateLabel` 拆回独立行（`}` 后空一行）；删掉 `pinyin_core.cpp` 里重复的空行；其它不动。
4. **版本**：`VERSION` 第三位 +1（main `0.2.8` → `0.2.9`）。第二位不许动。

## 不许

- 不许改 `kSuppressWeight`、抑制起始权重、半衰期；不许把抑制做成永久拉黑。
- 不许在 `keyEvent` 里做文件 IO、网络、大分配。
- 不许动 `~/.config/fcitx5/`，不许启动或重启 fcitx5，不许装包。
- 不许改第 1 轮已验证的排序语义：`rank()` 的 suppress 项、`unlearned_` 标记、`clearUnlearned`。
- 不许改 `VERSION` 前两位，不打 tag，不发 release。

## 交付物

- 上述代码与探针改动。
- `docs/verification/b29.md` 重写为第 2 轮：贴构建、12 条 unlearn 断言、6 个回归探针、check-deb、
  replay full / holdout、check-delivery 的原始输出。
- `## 3. 原始输出` 一节必须能独立看懂（PR 正文整节摘进去）。

## 预算

最多 10 轮，构建最多 3 次。第 4 轮之前 3 条新断言必须落地并跑绿。
