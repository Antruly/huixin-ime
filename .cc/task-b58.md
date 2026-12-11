# 任务：宽解缓存与 p99 回门槛，顺带收回排序退步（task-b58，closes: no）

Refs #183。共用的阶段 issue 不关；召回已经达标，这一单只收延迟与排序。

## 背景

`37df686`（b55-r3）被审查打回后仍合进了 `main`。它在 full 侧的收益是真的
（`miss 18→12`、`miss_parse 9→3`，九条目标只剩三条 `-1`），但代价也留在 `main` 了：

- 每个解析类键现在要跑 8 种切法各一次解码，再跑一次 wide n-best，单键 9 次解码；
- `p99` 从 2.94 ms 涨到 7.58 / 7.84 / 8.24 ms（三次），门槛是 ≤ 8 ms；
- holdout（commits 口径）`top1` 0.876→0.871、`top3` 0.962→0.940，base `top3` 0.948→0.907。

这一单只做两件事：把解码次数收回来，把被挤下去的排序拿回来。召回数字不许变差。

## 已核实事实

- 审查在 `e963380` 的 /tmp worktree 实测（`--weights-dir` 指向主工作区 `build/m9-weights`）：
  - full：`commits=2824 top1=0.974 top3=0.996 miss=12`、`miss_parse=3 miss_dict=9`、
    `events=2836 top1_all=0.970 top3_all=0.992`。
  - holdout 0.2：`commits=550 top1=0.871 top3=0.940`、`events=561 top1_all=0.854 top3_all=0.922`、
    `miss_parse=9`。
  - base：`commits=2758 top1=0.768 top3=0.907`、`events=2836 top1_all=0.747`。
  - `huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3`：`p99=8.24 / 7.58 / 7.84 ms`。
- `--report` 的 `full_rank` 列里仍为 `-1` 的三条：`sigjiao→四个角`、`doujais→都就爱上`、
  `dygwei→第一个为`。其余：`smde→说明的` 34、`jaingquang→景区昂` 29、`gogntogn→个哦概念图哦功能` 5。
- `src/pinyin_core.cpp:71-89`（b55-r3 新增常量）：`kMaxSegmentVariants=8`、`kMaxSegmentCandidates=20`、
  `kPerSegmentVariant=5`、`kMinSegmentKeys=4`、`kMaxRecallCandidates=10`、`kFrontMaxPerRoute=3`、
  `kWideNBest=32`（82 行）、`kMaxLooseCandidates=10`（83 行）。
- `src/pinyin_core.cpp:1483` `appendSegmentCandidates()`：`for (variant : corrector_->segments(decodeKeys, kMaxSegmentVariants))`
  里每个切法调一次 `decodeInto(variant.keys, …, kPerSegmentVariant)`——最多 8 次解码。
- `src/pinyin_core.cpp:588` `decodeWide()`：`parseUserPinyin()` + `decoder()->decode(lattice, graph, nbest, …)`，
  **没有缓存**；唯一调用点是 `appendLooseCandidates()`（`src/pinyin_core.cpp:1606`）。
- `src/pinyin_core.cpp:1132` `frontLoad` 判定：只有「非法拼音 + 长度在 `kMinSegmentKeys..kMaxRepairableKeys`
  + 不含分隔符 + 不是缩写」才走两路前置；合法串不进这条路径。
- `src/correction.h:47` `Corrector::variants()`、`src/correction.h:53` `Corrector::segments(keys, maxVariants)`。
- 开工时 `origin/main` 的 `VERSION` 是 `0.2.38`（以开工那一刻实值为准）。
- `#183` 的 holdout 门槛 0.881 在 551 条上要 486 条 hit，合并前 main 只有 480 条（0.876）。
  这个数字本单**不追**：本单只要回到 0.876/top3 0.962，别再往下掉。

## 要做

1. **每个键只解码一次。** 在 `PinyinSession` 加一份会话级缓存：`keys → (文本, 句子分, 音节数)`
   与 `keys → 切法列表`，键按「去掉分隔符后的串」归一，容量 32 条，超了整体清空。
   `appendSegmentCandidates()` 的 8 次 `decodeInto` 与 `appendLooseCandidates()` 的 `decodeWide`
   都先查这份缓存；同一串在一次组句里重复进来（`frontLoad` 的收集与落位两趟）不许再解码。
2. **切法去重后再解码。** `segments()` 返回的 `variant.keys` 可能重复；解码前按 `keys` 去重，
   并把 `kMaxSegmentVariants` 降到 4（`kPerSegmentVariant` 不动），实测三条 `-1` 仍要离开 `-1`。
3. **排序回退。** 前置只许发生在 `main` 的 `--report` 里 `full_rank=-1` 的键上；
   `--report-diff` 的 `moved_out_of_top3` 必须是 0（main 上 rank ≤ 3 的事件一个都不许出前 3）。
   base（无权重对照）与 holdout 的 `top3` 要回到合并前水平。
4. **`tests/correction/cases.tsv`** 追加 3 行，分别把 `sigjiao→四个角`、`doujais→都就爱上`、
   `dygwei→第一个为` 写进 `contains` 断言；已有行一行不改。
5. `VERSION` 第三位 +1（`0.2.38` → `0.2.39`；开工时 main 若已更高，按当时实值 +1）。

## 不许

- 不删宽解通道、不改 `rerank()` 打分、不动学习权重表、不动 UI / 设置。
- 不针对这九个键写死特判：不许把键值写进 typo 表、权重表或 `if (keys == …)` 分支。
- 不为达比率去调 holdout 参数；`--holdout 0.2` 的时间切点不许改。
- 不写仓库外的一次性脚本；数字只来自 `./build/huixin-*`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/pinyin_core.{h,cpp}`、`src/correction.cpp`（仅限切法去重所需）、
  `tests/correction/cases.tsv`、`VERSION`、`docs/verification/b58.md`。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- 上述缓存、切法去重、排序回退接线。
- `docs/verification/b58.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节），逐条贴：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --report /tmp/b58-full.tsv` 的 `commits=` 与 `events=` 两行；
  - 同上加 `--holdout 0.2` 的 `commits=` 与 `events=` 两行；
  - `--mode base` 的 `commits=` 与 `events=` 两行；
  - `./build/huixin-replay --report-diff <main 侧的 tsv> /tmp/b58-full.tsv` 的末行（`moved_out_of_top3=`）；
  - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 的**三行**原文；
  - `./build/huixin-probe --cases tests/correction/cases.tsv`、`./build/huixin-session-probe --cases tests/session/cases.tsv` 末行；
  - `./scripts/build.sh --deb` 的包名一行 + `./scripts/check-deb.sh` 末行。
- `## 4. 结论` 逐条对下表，实测列必须与 §3 数字一致。

  | 指标 | 要求 |
  |---|---|
  | full `miss_parse` | ≤ 3（保持合并后水平） |
  | full `top1` / `top3` | ≥ 0.974 / ≥ 0.996 |
  | holdout `commits` `top1` / `top3` | ≥ 0.876 / ≥ 0.962（回到合并前） |
  | base `top3` | ≥ 0.948（回到合并前） |
  | p99（三次最大值） | ≤ 8.00 ms |
  | `moved_out_of_top3` | 0 |
  | 九条目标 | 全部离开 `-1`，其中至少 1 条进前 3 |
  | session-probe / correction probe | `fail=0` |

## 预算

最多 12 轮，构建最多 3 次。第 1–3 轮做缓存与去重并跑 perf-probe；第 4 轮起每跑完
一组回放就把原始输出贴进文档；第 10 轮前三条 `-1` 必须已有名次。到预算没做到就停，
把本轮实测数字写进文档，不硬撑。
