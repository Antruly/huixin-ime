# 任务：换位补读不许把原串已有候选挤出表——laingji→量级 回到第 0 名（b108）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`60bf22e`（PR #672，b107-r3）去掉了换位补读的「挂钩子就不跑」那道门，冻结根口径里三条目标都进前 10，
但换到本仓库默认那份真实学习权重（`build/m9-weights`）后，`laingji` 的「量级」从第 0 名直接掉出候选表，
`full` 侧 `top1 2792 → 2791`、`miss 31 → 32`。本单只修这一条退化，不碰其它通道。

## 已核实事实

- `origin/main = 60bf22e`，`VERSION` = 0.3.24；`src/` 与 `tools/` 已与 main 同步。
- 换位补读的收集段在 `src/core/pinyin_core.cpp:2348-2391`，改后第一行门是：

  ```cpp
  2357:        if (!results.empty() &&
  ```

  改前这行是 `if (!ranker_.hasGlobalLookup() && !results.empty() &&`。
- 换位候选落位在 `src/core/pinyin_core.cpp:2751` 起，`place()` 从下标 1 开始只顶碎片槽，
  注释原文（`:2795-2799`）：「换名额：只顶掉原串第 2 条起的解码碎片，列表长度不变，已有候选的名次也不变。
  原串首条与真正的词条一条不动。」
- 原串候选拿名额在 `src/core/pinyin_core.cpp:2519`：

  ```cpp
  2519:        const std::size_t room =
  2520:            cache_.size() < kMaxCandidates ? kMaxCandidates - cache_.size() : 0;
  2523:        for (std::size_t i = 0; i < results.size() && added < room; ++i) {
  ```

  `kMaxCandidates = 20`（`:53`）。`room` 为 0 时原串候选一条都不进表——与上面那句「一条不动」冲突，
  先分清这两处哪一处丢的。
- 改前 `b92711e` / 改后 `60bf22e`，同机、`XDG_DATA_HOME` 指同一空目录、
  `--weights-dir /home/zwy/dev/huixin-ime/build/m9-weights`、同一份日志
  `~/.local/share/qingjian/records/input-log.jsonl`，`--mode full`：

  ```text
  改前 commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.131 miss=2
  改后 commits=2833 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.131 miss=3
  $ ./build/huixin-replay --report-diff 改前-full.tsv 改后-full.tsv --col full_rank
  rows=2941
  a_top1=2792 a_top3=2843 a_miss=31
  b_top1=2791 b_top3=2842 b_miss=32
  moved_out_of_top3=0
  moved=1
  keys=laingji text=量级 a=0 b=-1
  ```

- `--holdout 0.2` 两侧一致：`commits=558 top1=0.884 top3=0.948`，`report-diff` 的
  `a_top1=509 a_top3=546 a_miss=4` / `b_*` 同值、`moved=0`。
- 冻结根 `/tmp/hx-b105-r4-frozen`（`XDG_DATA_HOME` 与 `--weights-dir` 同指）上 #672 的收益可复现：
  `a_top1=2175 a_top3=2615` → `b_top1=2175 b_top3=2616`，`jiek 即可 -1→1`、`laingji 量级 -1→4`。
  这条口径下改完不许退回。
- 26 项探针在 `60bf22e` 上全绿（`session 38/38`、`smartpunct 99/99`、`key 22/22`、`punct 75/75` …），
  本单改动不得让任何一项掉。

## 要做

1. 先定位：在 worktree 里对 `laingji` 单串打点（可以在自己工作区临时加日志，交付前删掉），
   确认「量级」是 (a) 原串候选因 `room` 被换位候选吃光而没进表，还是 (b) 进表后被 `place()` 或
   之后的 `ranked_` 重建换掉。把判定用的原始输出贴进交付物。
2. 按定位改一处，把不变量写进代码注释：**原串解码的候选（至少前 3 条，含第 0 条）不许因为换位补读
   而消失或降位**；换位候选只能占用碎片槽或原串候选之后的空位。
3. 改完按上面四条口径各跑一遍对照组（默认权重 full / holdout / 冻结根 / 探针），把原始输出贴全。

## 不许

- 不改 `src/fcitx5/`、`data/`、`tools/` 之外的东西；不动 `VERSION` 之外的版本位。
- 不放宽判据（不许写「与 main 持平即通过」，不许只贴比率不贴绝对条数）。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 不许把「真机待人工」当结论交差；本单全部判据都能在本机跑出来。

## 交付物

- `src/core/pinyin_core.cpp` 的定位结论（注释或文档写清哪一步丢的）。
- `src/core/pinyin_core.cpp` 的最小改动 + `VERSION` 第三位 +1（开工时 `cat VERSION` 现读）。
- `docs/verification/b108.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - 定位阶段的原始输出；
  - 改前 / 改后 `--mode full --report` 两行 `commits=`、`--report-diff` 整段；
  - `--holdout 0.2` 的 `report-diff`；
  - 冻结根口径的 `report-diff`（`jiek` / `laingji` 两行仍在）；
  - 26 项探针的 `total=/pass=/fail=`；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `scripts/check-deb.sh` 的 `total=…pass=…fail=…`。
- `## 4. 结论` 逐条核对：`full top1 ≥ 2792`、`miss ≤ 31`、`moved_out_of_top3 = 0`、
  **改前 `full_rank >= 0` 的事件改后仍 `>= 0`**、holdout 四项同值、冻结根收益不丢、探针全绿。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 6 轮，构建最多 3 次（`--deb` 那次算在内）。

**第 3 次 Bash 之前写出 `docs/verification/b108.md` 骨架**（节标题 + 口径写满），第 8 轮之前必须改过 `src/`；
只写「第 10 分钟前建骨架」没有约束力，按次数卡。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
