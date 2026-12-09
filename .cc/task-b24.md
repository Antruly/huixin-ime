# 任务：同串重复选中即置顶（b24，Closes #264）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b18（#215）只让「重打 / 撤回改选」置顶。普通选择走的弱信号在真实会话里几乎不动：
`~/.local/share/huixin/logs/events-20261210.jsonl` 里 `jie` 三次选 `接`（第 4 位，间隔 68s、51s）、
`yg` 四次选 `应该`（第 3 位），候选顺序逐次完全相同；`ci` 的 `词` 02:32 到过第 1 位，02:37 又回第 3 位。
用户侧观感是「打了很多遍它还在这儿」。

## 已核实事实（2026-12-10 07:20，main `bf75edb`，VERSION `0.2.6`）

1. `src/session_rank.cpp:1301` 普通选择直接丢掉，不进会话证据：

   ```cpp
   case SignalKind::Selection:
       return;
   ```

2. `src/session_rank.cpp:1333-1345` `SessionTracker::queueSelection()` 只把
   `count >= 2 && index > 0` 的选择放进 `pendingSelections_`，5 秒后（`kSelectionSettle`）
   经 `settlePendingSelections()` 转正，再由 `Engine::settleLearning()` 交 `learner_->noteSelection()`；
   会话内排序器 `SessionRanker` 对这些选择没有任何正向证据。

3. 置顶表只有一处写入：`src/session_rank.cpp:868` `SessionRanker::noteRetype()` 写
   `retop_[pattern] = {text, current}`；读取在 `retopTarget()`（:889），TTL 用 `retopSeconds_`。
   `SessionTracker::queueStrong()` 里只有 `Retype` / `Retract` 会调它。

4. 现状探针：`./build/huixin-session-probe --cases tests/session/cases.tsv` →
   `total=30 pass=30 fail=0`，其中 5 条「重打置顶」全过，没有一条覆盖「普通选择重复」。

5. 现状下 2 次干净选择在探针里能把 `jie` 的 `接` 顶到第 1 位，但真实会话（cap=surrounding、
   中间夹其他上屏）3 次都不动 —— 说明这条路径对真实会话不可靠，别只照探针现状收工。

## 要做

1. 在 `SessionTracker` 里按 `(pattern, target)` 记本会话的选择次数：同一串、同一目标
   **第 2 次**干净选择（`queueSelection` 已判定的 `count >= 2 && index > 0`，且未被 `dirtySelections()` 作废）
   发生时，把该目标写进置顶表（新增 `SessionRanker::noteRepeatSelection(pattern, target)`，
   内部复用 `retop_` 与 `retopSeconds_` 的 TTL；不要复用 `noteRetype()`，它还会改 `retyped_` 口径）。
2. 第 1 次选择不许改序：一次性点错不该立刻改排。同一个 `(串, 目标)` 只记一次；换目标覆盖（同 `retop_` 语义）。
3. `retopTarget()` 的既有约束全部保留：候选列表里没有该目标就不生效、不跨串、过 TTL 回加权排序。
4. 在 `tests/session/cases.tsv` 追加用例，序列照抄真实日志（`idle` 用 60000 模拟 60 秒间隔）：
   - `jie` 三次 `select 3`，第三次 `expect-top1 接`；
   - `yg` 三次 `select 1`（探针基线里 `应该` 在第 2 位），第三次 `expect-top1 应该`；
   - `ci` 两次选中 `词` 后 `expect-top1 词`；
   - 反向：`jie` 只选 1 次，下一次 `expect-top1 节`（第 1 次不置顶）；
   - 干净口径：选中后立刻 `backspace` 打断，同串下一次 `expect-top1 节`。
5. 不动第 4 节以外的模块；`src/huixin.cpp` 只在确实需要传会话号时改，能不改就不改。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/punctuation.*`、`src/pinyin_core.*`、`tools/`、`docs/` 下其他文件。
- 不放宽「干净选择」口径，不动全局学习 `etaSelect` / `wMax` / 半衰期。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。

## 交付物

- `src/session_rank.{h,cpp}` 的改动（必要时 `src/huixin.cpp` 一行接入）。
- `tests/session/cases.tsv` 新增 5 条用例。
- `docs/verification/b24.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 的 `total=` 行（含新增用例）；
  - 新增 5 条用例单独跑一次的逐条 PASS/FAIL 输出；
  - `./build/huixin-replay`（`--mode base` 与 `--mode session`）的 top1 / holdout 行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对：第 1 次不置顶、第 2 次置顶、不造词、不跨串、TTL 过期回退、30 条旧用例无回归。
- `VERSION` 第三位 +1：`0.2.6` → `0.2.7`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

45 分钟内必须落地：先跑一遍旧用例记基线，再改代码，最后补文档；最多构建 4 次。
第 3 次构建前 `tests/session/cases.tsv` 与 `docs/verification/b24.md` 必须已在工作区。
