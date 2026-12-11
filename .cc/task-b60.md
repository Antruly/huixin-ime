# 任务：切法串补宽解 + 宽解名额覆盖 n-best（task-b60，closes: no）

Refs #183。本单按 b59 的取证结论动手：只补召回，不动打分、不动落位顺序。

## 背景

b59（`docs/verification/b59.md` §4）已把三条 `full_rank=-1` 的键判清：

- `sigjiao → 四个角`：8 条切法逐条只走 PinyinContext 解码，全部 `target_rank=-1`；
  而切法串 `si'ge'jiao` 的**宽解**第 9 条就是目标（§3.9）。切法通道根本没调宽解。
- `doujais → 都就爱上`：宽解召到，`wide n=33 target_rank=31`（§3.2），
  被 `appendLooseCandidates()` 的收集上限截掉，`final n=37` 里没有。
- `dygwei → 第一个为`：宽解召到，`wide n=33 target_rank=20`（§3.3），同样被收集上限截掉。

三条都不是 `rerank()` 压下去的，也不是解码器缺词。`miss_parse=3` 就是这三条。

## 已核实事实

- 开工基线（b58-r2 合入后的 main，实值以 `git show origin/main:VERSION` 与回放为准）：
  full `commits=2824 top1=0.974 top3=0.996 avg_rank=0.068 miss=12`、`miss_parse=3 miss_dict=9`。
- 代码位置（`src/pinyin_core.cpp`）：`decodeWide()` 588、`appendSegmentCandidates()` 1483、
  `appendLooseCandidates()` 1589、`rerank()` 1368、宽解尾部补充循环 1419–1423。
- main 现在的语义是「召回命中一律 `push_back` 到末尾」，本单保持。
- b58-r2 若已合入，分支里已有 `decodeCache_` / `DecodeCache` / `decodeCacheEntry()`、
  `kWideNBest=96`、`kMaxLooseCandidates=96`、`kMaxSegmentVariants=4`；
  开工先 `git log --oneline -12 -- src/pinyin_core.cpp` 和 `grep -n decodeCache src/pinyin_core.*` 确认。
  没合入就自己补一层键级 memo（键含 `keys` 与 n-best），不要回退别的单。

## 要做

1. **切法串补宽解。** `appendSegmentCandidates()` 里对每个切法串追加一次
   `decodeWide(variant.keys, kWideNBest)`（或短 n-best，够覆盖目标即可）。
   命中条目只 `push_back` 到列表末尾：不改已有候选次序、不给已有候选补纠错标记、
   不占前置名额。前置仍由 `kFrontMaxPerRoute=3` 控制。
2. **宽解名额拆开。** `appendLooseCandidates()` 把「收集上限」与「前置名额」分开：
   收集覆盖宽解 n-best（至少 32 条），前置仍每路 ≤3，其余走现有尾部循环追加。
3. **解码次数受控。** 上面两处共用同一层键级缓存，同一 `(keys, n-best)` 只解码一次；
   `p99` 硬线 8.00 ms。
4. `VERSION` 第三位 +1（按开工时 main 实值 +1）。
5. `tests/correction/cases.tsv` 追加 3 行：三条目标文本必须出现在候选里（名次不限）。
   已有行一行不改；若 b58-r2 也追加过，接着往后加。

## 不许

- 不改 `rerank()` 打分、不动学习权重表、不动 UI / 设置、不动 `docs/PLAN.md`。
- 不做头部插入、不做前置占位（b55-r3 与 b58 的排序退步就是这么来的）。
- 不写死键值或目标文本：不许出现 `keys == "sigjiao"` 这类分支，不许把三条写进任何表。
- 不针对 holdout / 评测集调参。
- 不写仓库外的一次性脚本；数字只来自 `./build/huixin-*`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/pinyin_core.h`、`src/pinyin_core.cpp`、`VERSION`、`tests/correction/cases.tsv`、
  `docs/verification/b60.md`。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

`docs/verification/b60.md`，`## 3. 原始输出` 至少包含（逐条原文，不手抄）：

- `./scripts/build.sh` 末尾 8 行；
- full 的 `commits=`、`events=`、`miss_parse=…` 三行；
- holdout 0.2 的 `commits=`、`events=` 两行；
- base 的 `commits=`、`events=` 两行；
- `--report` 里 `sigjiao` / `doujais` / `dygwei` 三行（`full_rank` 必须 ≥0）；
- `--report-diff`（main 侧 tsv vs 本单 tsv）的末行，含 `worse=` / `better=`；
- `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 的**三行**原文；
- `./build/huixin-probe --cases tests/correction/cases.tsv` 与
  `./build/huixin-session-probe --cases tests/session/cases.tsv` 的末行；
- `./scripts/build.sh --deb` 的包名一行 + `./scripts/check-deb.sh` 末行。

`## 4. 结论` 对下表逐条填实测值，必须与 §3 一致。

## 验收门槛

| 指标 | 要求 |
|---|---|
| `--report` 三条 `full_rank`（sigjiao/doujais/dygwei） | 三条都 ≥ 0 |
| full `miss` / `miss_parse` | ≤ 9 / = 0 |
| full `top1` / `top3` | ≥ 0.974 / ≥ 0.996 |
| full `avg_rank` | ≤ 0.070 |
| holdout `top1` / `top3` | ≥ 0.871 / ≥ 0.940 |
| base `top1` / `top3` | ≥ 0.768 / ≥ 0.907 |
| 逐行 `worse`（full 报表 vs main） | 0 |
| p99（三次最大值） | ≤ 8.00 ms |
| correction / session 探针 | `fail=0` |

`miss_dict`（词库缺口）不在本单范围，9 条不变差即可。

## 预算

最多 8 轮，构建最多 3 次。**30 分钟内必须有一次非空白的 `src/` 改动**（先看缓存是否已在 main，
再照 b59 §4 的两处改，别先重测基线）。第 4 轮前构建一次并跑完整回放；第 6 轮前文档写完。
到预算没做到就停，把实测数字写进文档，不硬撑。
