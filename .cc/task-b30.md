# 任务：Delete 撤销防误触——1 秒冷却、单次 3 个上限、起串/上屏复位（b30，Closes #284）

## 背景

b29（#280，PR #282，合并 `47ce934`）已把「候选上按 Delete 撤销该词的学习权重」做进 main：
会话证据/置顶清零、没有正向权重时写 `source=suppress` 的抑制、抑制按现有半衰期衰减、
当次候选窗立即重排、无候选时 Delete 照旧交给应用。本体可用。

缺的是任务单 §3「防误触」：1 秒冷却、单次输入最多撤 3 个、重新起串/上屏复位。
代码合并前后都没有这三项，本轮只补它，不重做已验证的撤销语义。

## 已核实事实（2026-12-10 12:50，main `47ce934`，VERSION `0.2.9`）

- Delete 分支在 `src/huixin.cpp:1018`，`:1032` 直接 `session->unlearn(keys, text)`，
  之后 `state->halfPunctPending = false; updateUI(...); filterAndAccept();`。
  没有时间判断、没有计数。
- `SessionRanker`（`src/session_rank.cpp`）与 `GlobalLearner`（`src/global_learner.cpp`）
  都没有撤销时间戳或撤销计数；全仓搜不到冷却实现。
- `PinyinSession` 的构造已经接受 `SessionClock`（`src/pinyin_core.h:91-93`，空则用 `steady_clock`），
  `PinyinSession::unlearn` 在 `src/pinyin_core.cpp:1481`，返回是否真的撤到了东西。
- `tools/unlearn_probe.cpp` 已有 `VirtualClock`（`:58`）并在 `:134`、`:185` 注入，
  能推进虚拟时间；Engine 级断言也用真实 `Engine` + 假输入框。新断言照这个脚手架写，不许 sleep。
- 现有 9 条断言（`docs/verification/b29.md` §3.1）覆盖：撤后名次、置顶标记与 `´`、别的串不受影响、
  全局权重清零 + 抑制 0.3、抑制半衰期（0.3→0.15）、无权重时也抑制、无候选 passthrough、
  引擎级标记、引擎级重打后名次。两条限制都不在其中。
- 顺手要修的格式问题：
  - `src/session_rank.cpp:670` 是 `}std::string candidateLabel(std::size_t index, std::string_view badge) {`，
    函数声明粘在上一个函数的右花括号后面；
  - `src/pinyin_core.cpp:1157-1158` 连续两个空行（`}` 之后、`// ranked_ 跟着 cache_` 之前）。
  CI 的 lint 不查这两个，但不符合仓库代码风格。

## 要做

1. **冷却与计数**，放在 `PinyinSession`（`src/pinyin_core.cpp`），用它的 `SessionClock`：
   - 不要在 `Engine::keyEvent` 里直接取 `std::chrono::steady_clock::now()`，否则探针无法在不 sleep 的前提下推进时间。
   - `PinyinSession::unlearn()` 开头加两道门：距上一次**有效**撤销不足 1 秒 → 返回 false 不撤；
     本次输入已撤满 3 个 → 返回 false 不撤。只有真撤下去的那次才刷新时间戳、计数 +1。
   - 复位：`resetSession()` 里清零；上屏 / 组句结束（`noteCommit` 那条路径）时也清零。
   - `Engine::keyEvent` 的 Delete 分支：冷却或超额时**仍然吞键**（候选窗里把 Delete 交给应用会删掉应用里的字），
     但不 `updateUI`、不清 `halfPunctPending`、不重复调用 `unlearn`。
     这个取舍在验收文档里写一句，说明为什么不把 Delete 放给应用。
2. **探针**：`huixin-unlearn-probe` 加 3 条，用 `VirtualClock` 推进时间：
   - `unlearn: cooldown blocked=1 ok=1`：0.5 秒内第二次 Delete 不改变候选序；
   - `unlearn: cap blocked=1 used=3 ok=1`：同一串连撤 4 次，第 4 次无动作；
   - `unlearn: reset after_commit count=0 ok=1`：上屏一次后计数复位，可以再撤 3 个。
   原有 9 条必须仍全过，`total=12 pass=12 fail=0`。
3. **格式**：`candidateLabel` 拆回独立行（`}` 后空一行再写声明）；删掉 `pinyin_core.cpp` 的重复空行。
4. **版本**：`VERSION` 第三位 +1（main `0.2.9` → `0.2.10`）。第二位不许动。

## 不许

- 不许改 `kSuppressWeight`、抑制起始权重、半衰期；不许把抑制做成永久拉黑。
- 不许改已合并的撤销语义：`SessionRanker::unlearn / suppressed / clearUnlearned`、`rank()` 的 suppress 项、
  `GlobalLearner::unlearn` 的写盘节流。
- 不许在 `keyEvent` 里做文件 IO、网络、大分配。
- 不许动 `~/.config/fcitx5/`，不许启动或重启 fcitx5，不许装包。
- 不许改 `VERSION` 前两位，不打 tag，不发 release。

## 交付物

- 上述代码与探针改动。
- `docs/verification/b30.md`：构建、12 条 unlearn 断言、6 个回归探针（session / punct / retop / learn /
  selection / config）、check-deb、replay full 与 holdout、check-delivery 的原始输出。
- `## 3. 原始输出` 一节要能独立看懂（PR 正文会整节摘进去）。

## 预算

最多 10 轮，构建最多 3 次。第 4 轮之前 3 条新断言必须落地并跑绿。
