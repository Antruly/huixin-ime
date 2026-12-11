# 任务：解析类剩余键收口与 miss_dict 判因（task-b61，closes: no）

Refs #183。本单接 b60 之后：只补召回，不动打分、不动落位顺序、不动词库。

## 背景

b60（`docs/verification/b60.md`）按 b59 §4 的取证做了两处：

- `appendSegmentCandidates()` 对每个切法串追加一次 `decodeWide()`，命中只 `push_back` 到末尾；
- `appendLooseCandidates()` 把「收集上限」与「前置名额」拆开，收集覆盖宽解 n-best（≥32），
  前置仍每路 ≤3。

b59 判清的三条键 `sigjiao → 四个角`、`doujais → 都就爱上`、`dygwei → 第一个为`
本应在 b60 后就进候选。本单先复核它们，再处理 `--report` 里剩下的解析类 `-1`，
并把 `miss_dict` 逐条判因写清楚（词库缺口不在可改范围，只给结论）。

## 开工先核（不许省）

```bash
git log --oneline -8 -- src/pinyin_core.cpp
grep -n "decodeWide\|kWideNBest\|kMaxLooseCandidates\|appendSegmentCandidates" src/pinyin_core.cpp
git show origin/main:VERSION
```

- **b60 若已合入**（`appendSegmentCandidates()` 里有 `decodeWide()` 调用、收集上限 >10），
  直接跑基线，不要重做 b60 的改动。
- **b60 若没合入**（main 上仍是 `kWideNBest=32` / `kMaxLooseCandidates=10` 且切法路不调宽解）：
  先把 b60 描述的两处补完，再往下做。不回退、不覆盖别的单的改动。
- 基线用 `--report` 落 tsv，本单所有名次都从 tsv 读，不手抄。

## 要做

1. **复核三条键。** `sigjiao` / `doujais` / `dygwei` 的 `full_rank` 必须 ≥0。
   仍为 `-1` 的，先判清是「宽解没召到」还是「召到又被截掉」，再改对应的那一处；
   不许用头部插入或前置占位把名次硬抬上来。
2. **剩余解析类 miss 收口。** 以 `HUIXIN_DEBUG_MISS=1` 列出剩余 `miss_parse` 键，
   逐条按 b59 的三种来源（切法通道没调宽解 / 宽解召到被截 / 解码器真缺）归类。
   属于前两种的必须修到 `full_rank ≥ 0`；属于第三种的在文档里写清依据。
3. **`miss_dict` 逐条判因（只文档）。** 剩下的词库缺口键逐条写出「目标文本 + 正确拼写 +
   现有词库有无该词」，并给出结论：是本仓能补的召回问题，还是纯词库缺口。
   不改词库、不加特判、不写死键值。
4. **解码量受控。** 新增的宽解调用必须走 b58-r2 的键级缓存，同一 `(keys, n-best)` 只解码一次；
   `p99` 硬线 8.00 ms。
5. `VERSION` 第三位 +1（按开工时 main 实值 +1，不要 +2）。
6. `tests/correction/cases.tsv` 追加剩余目标的行（至少 3 行，名次不限），已有行一行不改。

## 不许

- 不改 `rerank()` 打分、不动学习权重表、不动 UI / 设置、不动 `docs/PLAN.md`、不动词库数据。
- 不做头部插入、不做前置占位（b55-r3 与 b58 的排序退步就是这么来的）。
- 不写死键值或目标文本：不许出现 `keys == "..."` 这类分支，不许把目标写进任何表。
- 不针对 holdout / 评测集调参。
- 不写仓库外的一次性脚本；数字只来自 `./build/huixin-*`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/pinyin_core.h`、`src/pinyin_core.cpp`、`VERSION`、`tests/correction/cases.tsv`、
  `docs/verification/b61.md`。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

`docs/verification/b61.md`，`## 3. 原始输出` 至少包含（逐条原文，不手抄）：

- `./scripts/build.sh` 末尾 8 行；
- full：
  `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --report /tmp/b61-full.tsv`
  的 `commits=`、`events=`、`miss_parse=…` 三行；
- holdout：同命令加 `--holdout 0.2 --report /tmp/b61-hold.tsv` 的 `commits=`、`events=` 两行；
- base：`--mode base` 的 `commits=`、`events=` 两行；
- `--report` 里三条键（`sigjiao` / `doujais` / `dygwei`）的行，`full_rank` 必须 ≥0；
- 剩余解析类 miss 的 `HUIXIN_DEBUG_MISS=1` 原始行，以及每条的归类结论；
- `--report-diff`（main 侧 tsv vs 本单 tsv）的末行，含 `worse=` / `better=` / `moved=`；
- `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 的三行原文；
- `./build/huixin-probe --cases tests/correction/cases.tsv` 与
  `./build/huixin-session-probe --cases tests/session/cases.tsv` 的末行；
- `./scripts/build.sh --deb` 的包名一行 + `./scripts/check-deb.sh` 末行。

`## 4. 结论` 对下表逐条填实测值，必须与 §3 一致。

## 验收门槛

| 指标 | 要求 |
|---|---|
| `--report` 三条 `full_rank`（sigjiao/doujais/dygwei） | 三条都 ≥ 0 |
| full `miss_parse` | = 0（属于前两种来源的必须救回） |
| full `miss` / `miss_dict` | ≤ 9 / 9，且逐条有判因 |
| full `top1` / `top3` | ≥ 0.974 / ≥ 0.996 |
| full `avg_rank` | ≤ 0.070 |
| holdout `top1` / `top3` | ≥ 0.871 / ≥ 0.940 |
| base `top1` / `top3` | ≥ 0.768 / ≥ 0.907 |
| 逐行 `worse`（full 报表 vs main） | 0 |
| p99（三次最大值） | ≤ 8.00 ms |
| correction / session 探针 | `fail=0` |

## 预算

最多 8 轮，构建最多 3 次。**30 分钟内必须有一次非空白的 `src/` 改动**（先看 b60 是否已在 main，
别先重测一整轮基线）。第 4 轮前构建一次并跑完整回放；第 6 轮前文档写完。
到预算没做到就停，把实测数字和剩余键写进文档，不硬撑。
