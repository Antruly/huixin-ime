# 任务：my 重打纠正落盘——退格删掉「密钥」再重打选「没有」，重启首条必须是「没有」（b95，Closes #594）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节与 `.cc/TEMPLATE.md`。本模板的 `##` 七节不要增减。

## 背景

#593 修好了 A（`yigu`→「一股」跨表示传权在 `yg` 冷启动进第 1），但 B 没证：
`cold_start_my` 这条断言在 main 上本来就是绿的，预置权重键写错导致它什么都没测。
用户原报：`my` 上屏「密钥」→ 退格删掉 → 重打 `my` 选「没有」→ 再打 `my` 首条仍是「密钥」，
重启也一样。issue #594 有本轮实测。

b81-r3 只做 A 的收尾（撤回未验证的提位等级改动）并明确不声明 B 成立；B 全部在本单。

## 已核实事实

- `tools/xrep_probe.cpp:473` 写的是 `miyao\t密钥\t0.9000\t6\t6\ta\tb\tselect\t6`，
  而查询键是 `my`（`runColdStartRetype` 在 `:465`，`:596` 调用）。`miyao` 不参与 `my` 的排序，
  所以这条用例在 main 上恒绿。
- 把预置键改成 `my`（`my→密钥 0.9`），main 0.3.7 与 #593 合并后都是
  `xrep: cold_start_my my->没有 file=1 my_top=密钥 ok=0`。
- 同一轮跑完夹具 `learning/weights.tsv` 只有 `yg→一股 0.0032 sibling` 一行，
  **没有 `my→没有 retype`**：纠正信号在这条路径上根本没写出来。
- 落盘入口是 `SessionTracker` 的纠正钩子：`src/core/session_rank.cpp:1770-1771`
  （`if (corrected && correctionHook_) correctionHook_(keys, committed);`），
  `corrected` 由 `noteCommit` 判定；钩子接到 `GlobalLearner::noteCorrection`
  （`src/core/global_learner.cpp:752`，`:780` 写 `entry.source = "retype"`）。
- `SessionTracker::noteRetype`（`src/core/session_rank.cpp:1371`）→ `queueStrong(SignalKind::Retype)`
  （`:1479`）是会话内那条路，不落盘。
- 真机的调用顺序在适配层：`src/fcitx5/huixin.cpp:1470` 在上屏后退格时调 `session->deleteCommitted(1)`，
  `:1256` 装 `setCorrectionHook`。探针的 `pick()` 帮助函数（`tools/xrep_probe.cpp:161` 一带）
  与真机顺序未必一致，先对齐再判。
- 当前 main 版本 0.3.7。full 回放基线（本机主工作区 `--weights-dir build/m9-weights`）：
  `commits=2834 top1=0.978 top3=0.995 avg_rank=0.131 miss=2`；holdout 0.2：`commits=559 top1=0.893`。

## 要做

1. 先把夹具改成能复现：`runColdStartRetype` 的预置行键改成 `my`，跑一遍确认在**未改动源码**上红
   （期望 `my_top=密钥 ok=0`），把这个「红」的原始输出记进文档。
2. 定位纠正信号为什么没产生：在 `noteCommit`（`src/core/session_rank.cpp`）里核 `corrected` 的判定条件，
   和 `deleteCommitted`（`src/core/pinyin_core.cpp:3367`）之后的状态对照；判断是「会话没判成重打」
   还是「判成了但钩子没接 / 没写」。用探针打印 `corrected` 与否作为证据，不要猜。
3. 一处最小修复：让「已上屏 → 退格删掉 → 重打同串 → 选别的词」这条路必定产出
   `retype` 源条目并落盘（`learning/weights.tsv` 里能看到 `my→没有 … retype`）。
   不许只改探针把断言凑绿——断言红的那一侧要能贴出改动前后的对照。
4. 重启后同串首条必须是纠正后的目标（`promotionLevel` 已按 retype 置顶，本单不改这条规则），
   且「密钥」仍在候选里只降位。
5. 若发现根因在适配层调用顺序而不是 core，就在 `tools/xrep_probe.cpp` 复制真机的调用顺序，
   并在文档里写清「core 未改、问题在调用序」——不许把 core 改成为探针服务的特判。

以上对应 issue #594 的验收 4/1/2/3/5 条（4→①、1→④、2→④、3→④、5→回放），§4 结论按这五条逐条判，
不许用「自动项全过」代替 #594 验收 1–3 的实测。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/replay.cpp` 的评测口径；不按具体汉字 / 键值加特判；`keyEvent` 里不做文件 IO。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 不引用仓库外的临时脚本做分析（会用 `/tmp` python 跑到超时）。

## 交付物

- `tools/xrep_probe.cpp` 的夹具修正（预置键 `my`）+ 必要的 core 修复。
- `docs/verification/b95.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改动前同一夹具的红（`cold_start_my … my_top=密钥 ok=0`）；
  - 改动后的绿（`cold_start_my … my_top=没有 ok=1`）与 `learning/weights.tsv` 里
    `my→没有 … retype` 那一行；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 的 `total=`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对上面 5 条。
- full / holdout 回放原始输出（`--weights-dir build/m9-weights`），与上面基线逐项比。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 10 轮，构建最多 4 次。第 3 次 Bash 之前先写出 `docs/verification/b95.md` 骨架；
第 10 轮前必须改过 `src/` 或 `tools/`，否则只交判死文档，不要原样重排。
