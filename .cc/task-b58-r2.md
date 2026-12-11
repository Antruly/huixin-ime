# 任务：缓存保留、召回只接末尾（task-b58-r2，closes: no）

Refs #183。共用的阶段 issue 不关。PR #426 已被审查打回，本单只做它没做对的一半。

## 背景

b58 的缓存与宽解量是对的，落位那一步把排序赔进去了。审查在 PR #426 上实测（独立 worktree，
两边同一份 `build/m9-weights`、同一份 `input-log.jsonl`）：

- 好的部分：`p99` 三次 `5.39 / 5.06 / 5.23 ms`（main `7.60 / 7.07 / 7.08`）；
  full `miss 12 → 9`、`miss_parse 3 → 0`。
- 坏的部分：full `top1 0.974 → 0.972`（绝对命中 2763 → 2761）、`avg_rank 0.068 → 0.129`；
  holdout `top1 0.871 → 0.863`、`top3 0.940 → 0.933`，绝对命中 480 → 478，逐行比 `worse=12 better=4`。
- 救回的三条落在名次 50 开外：`sigjiao→四个角 91`、`doujais→都就爱上 55`、`dygwei→第一个为 50`。
  等于没救，但每条都从前面挤掉了 2–3 个原本排第一的候选。

## 已核实事实

- 开工基线在 `origin/main = 2614957`，`VERSION` 是 `0.2.39`。审查实测（`--weights-dir` 指主工作区 `build/m9-weights`）：
  - full：`commits=2824 top1=0.974 top3=0.996 mrr=0.985 avg_rank=0.068 miss=12`，
    `miss_parse=3 miss_dict=9`，`events=2836 top1_all=0.970 top3_all=0.992`。
  - holdout 0.2：`commits=550 top1=0.871 top3=0.940 mrr=0.910 avg_rank=0.680 miss=11`，
    `events=561 top1_all=0.854 top3_all=0.922`。
  - base：`commits=2758 top1=0.768 top3=0.907 mrr=0.847 avg_rank=0.781 miss=78`。
  - `huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3`：`p99=7.60 / 7.07 / 7.08 ms`。
- 分支 `origin/task/task-b58-1211170750`（PR #426，已关，分支保留）的实测：
  full `commits=2827 top1=0.972 top3=0.995 avg_rank=0.129 miss=9`、`miss_parse=0`；
  holdout `commits=553 top1=0.863 top3=0.933`、`miss_parse=6`；p99 `5.39/5.06/5.23`。
- 那份分支里可以直接复用的三处：`PinyinSession::decodeCache_`（含 `DecodeCache` / `decodeCacheEntry()`
  / `kDecodeCacheCap=32`）、`segments()` 按 `variant.keys` 去重且 `kMaxSegmentVariants` 8→4、
  `kWideNBest`/`kMaxLooseCandidates` 32→96。拿法：`git fetch origin task/task-b58-1211170750`，
  然后 `git diff origin/main FETCH_HEAD -- src/`。
- 不要复用的是落位：`frontLoad` 里那段 `cache_.insert(begin() + originBegin + 1, front...)` 与
  `recall_` 的头部插入。b55-r3 留下的「头部插入」是这两轮排序退步的根源。
- `src/pinyin_core.cpp` 里 `appendSegmentCandidates()` 与 `appendLooseCandidates()` 现在的行为是
  「召回命中一律 `push_back` 到末尾」——这就是 main 的既有语义，本单保持它。
- 上一轮 `task-b58.md` 第一轮空跑（代理未产出改动），日志 `.cc/logs/cc-task-b58.md-1211162030.log`。

## 要做

1. **只取缓存与解码量。** 把 `origin/task/task-b58-1211170750` 里的
   `decodeCache_`、`DecodeCache`、`decodeCacheEntry()`、`decodeInto()` 的缓存分支、
   `segments()` 去重、`kMaxSegmentVariants=4`、`kWideNBest=96`、`kMaxLooseCandidates=96`
   移植到 `main` 上。缓存必须是纯 memo：命中与未命中给出的候选、次序、标记逐字节相同。
2. **召回一律接末尾。** 删掉 b58 的 `recall_` 头部插入与「落到原串首条之后」的落位，
   恢复 main 的写法：切分/宽解召回的条目只 `push_back`，不改任何已有候选的次序，也不给
   已有候选补纠错标记。`kMaxCandidates`、`kMaxSegmentCandidates`、`kPerSegmentVariant` 保持 main 的值
   （b55-r3 把原始串名额改小过，b58 又改回去——这一处按 main 现状，不跟任何一轮走）。
   若接上后 `worse≠0` 或 full `top1` 掉下 0.974，先把 `kMaxSegmentVariants` 回退到 8
   （只保留按 `variant.keys` 去重），再测一次：缓存与去重本身不该改任何候选的次序。
3. `VERSION` 第三位 +1：`0.2.39` → `0.2.40`（开工时 main 若已更高，按当时实值 +1）。

## 不许

- 不改 `rerank()` 打分、不动学习权重表、不动 UI / 设置。
- 不写针对具体键的特判（不许把 `sigjiao`/`doujais`/`dygwei` 写进代码或权重表）。
- 不做三条 `-1` 键的归因（那是 `task-b59.md`），不 grep `.cc/logs/` 历史。
- 不写仓库外的一次性脚本；数字只来自 `./build/huixin-*`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/pinyin_core.h`、`src/pinyin_core.cpp`、`VERSION`、`docs/verification/b58-r2.md`。
  `tests/` 只在探针因行为变化失败时允许改，且必须在文档里逐行说明改了哪条、为什么。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- 上述接线。
- `docs/verification/b58-r2.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节），逐条贴：
  - `./scripts/build.sh` 末尾 8 行；
  - full 的 `commits=` 与 `events=` 两行，以及 `miss_parse=… miss_dict=…` 那一行；
  - holdout 0.2 的 `commits=` 与 `events=` 两行；
  - base 的 `commits=` 与 `events=` 两行；
  - `./build/huixin-replay --report-diff <main 侧 tsv> /tmp/b58r2-full.tsv` 的末行；
  - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 的**三行**原文；
  - `./build/huixin-probe --cases tests/correction/cases.tsv` 与
    `./build/huixin-session-probe --cases tests/session/cases.tsv` 的末行；
  - `./scripts/build.sh --deb` 的包名一行 + `./scripts/check-deb.sh` 末行。
- `## 4. 结论` 逐条对下表，实测列必须与 §3 一致。

  | 指标 | 要求 |
  |---|---|
  | full `top1` | ≥ 0.974（报表 `full_rank=0` 的行数 ≥ 2763，与 main 持平） |
  | full `top3` | ≥ 0.996 |
  | full `avg_rank` | ≤ 0.070 |
  | full `miss` / `miss_parse` | ≤ 12 / ≤ 3 |
  | holdout `top1` / `top3` | ≥ 0.871 / ≥ 0.940 |
  | base `top1` / `top3` | ≥ 0.768 / ≥ 0.907 |
  | p99（三次最大值） | ≤ 8.00 ms |
  | `moved_out_of_top3` | 0 |
  | 逐行 `worse`（full 报表 vs main） | 0 |
  | session-probe / correction probe | `fail=0` |

## 预算

最多 8 轮，构建最多 3 次。**30 分钟内必须有一次非空白的 `src/` 改动**（先把分支里的缓存
`git diff` 出来照着搬），不要先重测基线——基线数字全在上面。第 4 轮前构建一次并跑完整三组回放；
第 6 轮前文档写完。到预算没做到就停，把实测数字写进文档，不硬撑。
