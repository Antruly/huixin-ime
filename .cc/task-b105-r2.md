# 任务：b105 第 2 轮——验收文档全是「待填」，重跑审计并把原始输出落进 §3（b105-r2，Refs #647）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第 1 轮（PR #652，commit `0607d28`）给出了 `src/core/correction.cpp` 的改动，但
`docs/verification/b105.md` 交的是空骨架：9 处「（待填）」，§3 五节一行输出都没有，
PR 正文「## 验证」里同样是「（待填）」。按任务单的交付自检，缺验收文档整轮判废，
代码不可合并。本轮只解决这件事：把改动接回来，用真实输出把 §3 填满；如果数字站不住，
就说明站不住，不要调阈值凑数。

## 已核实事实

- `0607d28` 的改动：`Corrector::learnedTargetsNear()` 里给 `Hit` 加 `edit` 种类，
  「多打一位」时对「删末位后仍是合法全拼」的候选跳过召回（`src/core/correction.cpp:727-745` 附近），
  `VERSION` 0.3.18 → 0.3.19。这是本轮唯一实现，别从零重写。
- `docs/verification/b105.md`（`0607d28`）74 行，`grep -c 待填` = 9，§3.1–§3.5 全空。
- 审查侧在 `0607d28` 上 `./scripts/build.sh`（18s，全绿）后，用**空数据根**和
  `$HOME/.local/share` 两种数据根各跑一遍 7 条目标串的 `--keys`，与 `origin/main`（`65972cb`）
  构建逐条相同：

```text
gundong    滚动  rank=0      hengxiang  横向  rank=0      liangduan  两段  rank=1
shangchuan 上传  rank=0      xiangxi    详细  rank=0      yixia      一下  rank=0
zhengyi    争议  rank=0
```

  即：`--keys` 这一路**看不出差异**，第 1 轮日志里的 `savable_top3=40` 无法用这条命令复现。
  所以 §3 必须给的是 `--retype-audit` 的前后对照，不是 `--keys` 的名次表。
- 第 1 轮运行日志 `.cc/logs/cc-task-b105.md-1214083350.log` 里最后一次审计是
  `savable_top3=40`（目标 ≥40），但冻结口径（`XDG_DATA_HOME` 只含 `weights.tsv` 的拷贝、
  `--weights-dir` 同一份、`--log` 同一份 `input-log.jsonl`）没有写进任何文档，别人复现不了。

## 要做

1. 第 10 分钟前先建 `docs/verification/b105-r2.md` 骨架，六节标题与口径写满（含数据根构造命令原文）。
2. 接回 `0607d28` 的实现（`git cherry-pick` 或手工重放同一处改动，别改别的地方）。
3. 用冻结口径跑改前（`origin/main`）/改后两套 `--retype-audit`，把**原始输出整段**贴进 §3.1；
   7 条目标串逐条名次贴 §3.2；full 与 holdout 的 `--report-diff` 计数贴 §3.3；
   `./scripts/build.sh` 末尾 8 行与 `--deb` 包名贴 §3.5。
4. `savable_top3` 未到 40、或 `moved_out_of_top3` 不为 0，就照实写进 §4 并说明卡在哪，
   不许改阈值、不许只挑好数据根。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `data/`、`assets/`、`tests/`；不动 `weights.tsv`；不新增调试钩子留在 `src/`。
- 不在文档里写「自动项全过」这类没有原始输出的结论。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/correction.cpp` 的同一处改动（可与 `0607d28` 等价）。
- `docs/verification/b105-r2.md`：`## 3. 原始输出` 五小节全有真实输出（PR 正文自动摘这一节），
  `## 4. 结论` 逐条核对 `savable_top3 ≥40`、`moved_out_of_top3=0`、7 条目标串名次。
- `./scripts/build.sh` 与 `./scripts/build.sh --deb` 都能过，包名与 `VERSION` 一致。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 2 轮，构建最多 3 次。第 1 轮结束前必须有 `docs/verification/b105-r2.md` 的 §3.1 与 §3.2 落地；
第 2 轮只补 §3.3–§3.5 与 §4。到预算还没填满 §3，就在 §4 写清缺哪一段、为什么。

**第 10 分钟前先建文档骨架**，再动 `src/`。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。
