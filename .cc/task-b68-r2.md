# 任务：holdout 非首选逐条判因——25 条先落表，再分桶（task-b68-r2，closes: no）

Refs #183。上一轮（task-b68）跑了 45 分钟、175 次 Bash、一行文件都没落地就被判「代理未产出改动」出队。
本单只改一件事：**先把表写进文档，再继续算**。目标不变——给 b70 一份能直接动手的分桶清单。

## 背景

`#183` 七项门禁里 holdout `top1` 还差 9 条（`0.865` vs 门槛 `0.881`）。池子就是 `full_rank` 1–2 的那批事件。
b70（issue #455）要「按 b68 的分桶挑一桶改一处」，所以必须先把这 25 条逐条判清「首条靠哪个分量压住目标」。

上一轮失败原因（`.cc/logs/cc-task-b68.md-1212022547.log`）：全程用 `awk` 反复拼 `/tmp` 中间表，
到超时也没写文档。本单把「先落表」写成硬节奏，不许先做全量分析。

## 已核实事实

- 工具现成：`--holdout 0.2` 与 `--report` / `--report-detail` 可以同用（`tools/replay.cpp` 的互斥表只挡
  `--report-diff` 与 `--wide-cost`），写出的行就是 holdout 段。
- 基线命令与整行输出（2026-12-12 02:2x，`origin/main` = `cae16e8`）：

  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full \
      --holdout 0.2 --weights-dir build/m9-weights --report /tmp/holdout.tsv --report-detail
  holdout_from=2026-12-07T02:06:13+08:00 learning_commits=2353 holdout_commits=588 learning_events=2923 holdout_events=746 rebuilt_weights=1049 commits=554 top1=0.865 top3=0.933 mrr=0.904 avg_rank=0.939 miss=7 events=561 top1_all=0.854 top3_all=0.922 mrr_all=0.892 miss_parse=6 miss_dict=1 miss_truncated=0
  ```

  日志增长会让数目小幅变化，重跑后以实跑为准并注明差异。
- candidate 侧名次分布：`rank==0` 479、`rank==1` **25**、`rank==2` 13、`rank>=3` 37、`rank<0` 7。
- 25 条里 22 条两侧分数非空，且 `target_score < first_score`（gap 0.0167–0.4026）；名次与分数一致，不是排序 bug。
- 4 条两侧分数为空（`chul`、`meii`、`fabyu`、`zhidign`）：`ranked_` 与 `cands` 不同长，详情字段没填。

## 硬节奏（违反即停）

1. **第 1 次写文件必须发生在第 10 次 Bash 之前**：先 `Write` 建 `docs/verification/b68.md`，
   内容至少含：标题、基线命令与整行输出、「25 条表」空表头、「分桶」空节。
2. 之后每判清 5 条就 `Edit` 把这几行填进表里。**不许攒到最后一次性写**。
3. 第 20 次 Bash 前表必须已有 ≥10 行；第 40 次 Bash 前 25 行必须齐。
4. 预算用完还在算 → 立刻停止分析，把已有的行落进文档，写「没判清的还有哪几条」。

## 要做

1. 重跑一次上面的命令，把报表留仓库外（`/tmp`），命令与整行输出入文档 §3。
2. 文档 §2 给一张 25 行表，列固定：`keys` / `目标` / `首条` / `full_rank` / `first_score` / `target_score` /
   `gap` / `差在哪一项`（`base|session|global|context|penalty|suppress|无分`）/ 一行判语。
3. 按「差在哪一项」分桶：每桶写条数、gap 区间，并贴出「各桶条数之和 = 25」的算术行。
4. 每桶末尾一条最小改动建议，固定三行以内：
   `改点：<文件:行号 + 一句话>` / `预期救回天花板：<N 条>` / `对 full 侧的风险：<一句话>`。
   只到「改哪个常量/哪个分支」级别，不写成设计稿。
5. 结尾「本单没做到的事」：哪几条判不清、缺什么证据。宁缺勿猜。

## 不许

- 不许改 `src/`、`tools/`、`data/`、`tests/`、`CMakeLists.txt`、`VERSION`——本单一行代码都不改。
- 不许写仓库外的一次性分析脚本；`awk` 一行流要贴全命令。
- 不许在文档落地前连续做超过 10 次 Bash 调用。
- 不许引用旧文档的 full 侧数字；要写 full 名次就本单实跑 `--mode full --report`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`；不许跑 `fcitx5`、`dpkg`、`apt`。
- 文档、注释、提交信息里不出现任何代理/IDE 工具名。

## 交付物

- `docs/verification/b68.md`：
  - `## 3. 原始输出`：重跑命令与整行输出、名次分布的 `awk` 与输出、25 条表的生成 `awk` 与输出、
    `./scripts/build.sh` 末尾 8 行。
  - `## 2.` 25 行表与分桶；`## 4. 结论`：分桶加总算术 + 「下一单天花板＝可救回 N 条」一句话。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可。**

## 预算

最多 3 轮，构建最多 1 次。第 1 轮必须写文档骨架 + §3 命令输出；第 2 轮必须出 ≥15 行表；
第 3 轮补齐 25 行 + 分桶 + 建议。到预算没做完就停，写明缺哪几条。
