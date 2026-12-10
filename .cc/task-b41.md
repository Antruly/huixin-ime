# 任务：回放口径修正——miss 与 commits 分开报，补一组全量基准（Closes #325）

## 背景

`tools/replay.cpp` 的 `recordRank()` 只在定位到候选时 `++commits`，定位不到只 `++miss`；
`printStats()` 用 `commits` 当 `top1/top3/mrr/avg_rank` 的分母。结果「救回一条以前
打不出的事件」会同时抬分母：分子不变、比值下降。b34 的补 g 就是这样把 `top1`
从 0.799 报成 0.795，而绝对命中 2178 与 2592 两侧相同。
覆盖率与排序质量被揉进一个数，谁也没法拿它当门槛。

## 已核实事实

- `recordRank()`（`tools/replay.cpp:846`）：
  `rank < 0` → `++stats.miss` 后 `return`；否则 `++stats.commits`、累 `rank`/`mrr`、
  名次为 0 记 `top1`、`< 3` 记 `top3`、并按 `bucketOf(keyCount)` 记桶。
- `printStats()`（`:892` 起）`count = commits`，四个比值都除 `count`；
  `withMiss` 时才多打 `miss=` 与 `miss_parse/miss_dict/miss_truncated`。
- `printBuckets()`（`:929` 起）同样用 `bucketCommits[i]` 做分母。
- `Stats` 字段在 `:405` 起：`commits/top1/top3/retype/retract/miss/missParse/...`，
  桶数组 `bucketCommits/bucketTop1`。
- `--report` 的 TSV 表头与行在 `:1261` 起（列：`date commits top1 top3 ...`）。
- 现在 main 的口径实例：`commits=2727 top1=0.799 top3=0.950 mrr=0.876 avg_rank=0.496 miss=104`；
  2178/2727 = 0.7987，2592/2727 = 0.9505。
- `miss` 分三类且三者之和等于它：`miss_parse`、`miss_dict`、`miss_truncated`。
- 日志样本：`~/.local/share/qingjian/records/input-log.jsonl`（回放只读这一份）。

## 要做

1. `Stats` 加 `events` 与 `bucketEvents[3]`，在 `recordRank()` 里两条路径都累加
   （定位到和 miss 都算一个事件）。老字段语义一行不动。
2. `printStats()` 在原 `commits=...` 行**之后**加一行
   `events=<n> top1_all=<x> top3_all=<y> mrr_all=<z>`（miss 对 mrr 记 0，
   `avg_rank` 只对定位到的条数求，另打 `avg_rank_located=`，写清定义）。
   三位小数，与老行同格式。
3. `printBuckets()` 每行末尾追加 ` events=<n> top1_all=<x>`。
4. `--report` TSV 末尾追加 `events`、`top1_all`、`top3_all`、`mrr_all` 四列，表头同步；
   老列不删、不换位。
5. **基线重测**：同一份日志跑 `--mode full --report`（main 侧）与 `--mode full --holdout 0.2`，
   把老口径与新口径两组数都记进验收文档；同时给出「拿 b34 分支日志同一份重算」的对照
   （`2178/2831`、`2592/2831` 应由工具自己算出来，不是手写）。
6. `docs/PLAN.md` §6.1 的口径说明补一段：老口径 = 只算定位到的，新口径 = 全量；
   `.github/issues/M9.md` 与 `#53` 的达标线按新口径重写（#53 用 `gh issue edit` 改正文，
   **不要关**）。
7. `VERSION` 第三位 +1：按开工时 `origin/main` 上的值加一（写单时 `0.2.16`；
   若期间别的单先合入，按实际值递增，不许写更小的数）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`、`gh issue close`。
- 不改任何排序、学习、解码代码；不改 `miss_*` 的判定；不改历史验收文档里的数字。
- 不删老输出行、不改老行的字段顺序（下游脚本按位置取值）。
- 不把老口径说成「错」：它只是只算定位到的那部分，新口径是补一个全量视角。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/replay.cpp` 的 `events` 计数与两条新输出行、TSV 四列、`docs/PLAN.md` 口径段落、
  `.github/issues/M9.md` 与 #53 正文的达标线、`VERSION`。
- `docs/verification/b41.md`，必须有 `## 3. 原始输出`：
  - `--mode full --report build/b41-a.tsv` 的老行与新 `events=` 行原文；
  - `--mode full --holdout 0.2` 同上；
  - `head -1 build/b41-a.tsv`（新表头）与 `sed -n '2p' build/b41-a.tsv`；
  - `gh issue view 53 --json body` 里的达标线片段（改后）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条写：新口径下的 `top1_all`/`top3_all`、两者与老口径的差、桶口径是否自洽
  （三个桶的 `events` 之和等于总 `events`）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 70 轮，构建最多 3 次。第 30 轮之前新 `events=` 行必须能打出来；做不到就停下，
把卡点（桶数组接入、report 列对齐、阈值口径）写进验收文档。
