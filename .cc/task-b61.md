# 任务：解析类召回保留与 p99 收口（task-b61，closes: no）

Refs #183。本单接 b60 的实现继续：只动宽解的次数与落位方式，不动 `rerank()` 打分、不动学习权重、不动词库。

## 背景

b60（PR #436，分支 `af9393c`，**已打回但分支保留**）已完成两处：

- `appendSegmentCandidates()` 对前 3 个切法串各宽解 10 条，命中走 `recallRoute_=2`，不进前置、只接末尾；
- `appendLooseCandidates()` 收集上限抬到整份 n-best（`kMaxLooseCandidates = kWideNBest = 32`），前置仍每路 ≤3，另加 `kFrontScanPerRoute=10` 把前置扫描窗口钉在 main 的口径。

结果：`miss_parse` 3→0、`miss` 12→9、逐行 `worse=0`、绝对 `rank==0` 条数 2763 与 `rank<=2` 条数 2824 都和 main 相同；**但 p99 同机配对 4 对全部超线**（本单 8.81/9.12/8.43/9.37 ms，main 7.70/7.31/7.04/6.99 ms），而且三条目标落在第 64/58/50 名。

一句话：召回对了、排序没动，代价是击键路径上多了最多 3 次格解码。**本单只解决这个代价，保住能保的召回。**

开工先看现成实现，不要重头设计：

```bash
git show af9393c -- src/pinyin_core.cpp src/pinyin_core.h
```

## 开工先核（不许省）

```bash
git log --oneline -5 origin/main
git show origin/main:VERSION
grep -n "kWideNBest\|kMaxLooseCandidates\|kMaxSegmentVariants\|kFrontMaxPerRoute" src/pinyin_core.cpp
```

- b60 的改动**不在** main 上（PR #436 已打回）。按 `git show af9393c` 的 diff 抄进来再改，别从零写。
- 基线数字自己跑：full / holdout / base 三组 + 两份 `--report` tsv。

## 要做

1. **先把 b60 的召回搬进来**（`wideDecoded()` 缓存、切法串宽解、收集上限拆开、`kFrontScanPerRoute`）。
2. **把 p99 压回 8.00 ms 以内。** 允许的手段（择一或组合，按实测选）：
   - 减少切法宽解的变体数（1–2 个）或每个变体的条数；
   - 只在当前候选不足一页时对切法串宽解；
   - 复用 `wideDecoded()` 的键级缓存，同 `(keys, n-best)` 只解一次。
   **不许**把宽解挪到按键路径之外的后台线程、不许加自绘窗口、不许改 `rerank()`。
3. **能保的召回必须保住。** 优先级：`doujais → 都就爱上`（宽解第 31 条）、`dygwei → 第一个为`（第 20 条）、
   `sigjiao → 四个角`（需要第 3 个切法串 `si'ge'jiao` 的宽解第 9 条）。
   压 p99 时 `sigjiao` 可以放弃，`doujais` / `dygwei` 不能丢；放弃的要写清实测依据。
4. `VERSION` 第三位 +1（按开工时 `origin/main` 实值 +1，不要 +2）。

## 判据（一律用绝对条数，不用比率反推）

| 指标 | 要求 |
|---|---|
| full `rank==0` 条数（tsv 数 `$7=="0"`） | ≥ main 实测（当前 2763） |
| full `rank<=2` 条数（tsv 数 `$7>=0 && $7<=2`） | ≥ main 实测（当前 2824） |
| 逐行 `worse`（`--report-diff`，main 侧 tsv vs 本单） | 0 |
| `moved_out_of_top3` | 0 |
| full `miss` / `miss_parse` | ≤ 10 / ≤ 1 |
| `doujais` / `dygwei` 的 `full_rank` | 都 ≥ 0 |
| `sigjiao` 的 `full_rank` | ≥ 0，或者文档写清「为 p99 放弃」的实测依据 |
| p99（同机配对，见下） | 三次最大值 ≤ 8.00 ms |
| correction / session 探针 | `fail=0` |

比率（`top1=` / `top3=` / `avg_rank=`）照贴，只作记录：召回深名次目标会让 `commits` 变大、比率必降，
b60 已用 `--report-diff` 证明分子没变，不作为门槛。

**p99 测量协议**：先在同机准备 main 侧构建（`git worktree add --detach /tmp/b61-main origin/main` + `./scripts/build.sh`），
然后同一时段交替跑：

```bash
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
/tmp/b61-main/build/huixin-perf-probe --log /tmp/b61-main/tests/replay/sample.jsonl --repeat 3
```

各 3 次，贴 6 行原文与每次的 `p99=` 值；只贴单独一次不算。

## 不许

- 不改 `rerank()` 打分、不动学习权重表、不动 UI / 设置、不动 `docs/PLAN.md`、不动词库数据。
- 不做头部插入、不做前置占位、不把召回条目塞进 `recall_` 的前置段。
- 不写死键值或目标文本：不许出现 `keys == "..."` 这类分支，不许把目标写进任何表。
- 不针对 holdout / 评测集调参。
- 不写仓库外的一次性脚本；数字只来自 `./build/huixin-*`。
- 不改 `tests/correction/cases.tsv`（`huixin-probe` 没有「名次不限」模式，硬写只会出必失败或语义错误的用例）。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/pinyin_core.h`、`src/pinyin_core.cpp`、`VERSION`、`docs/verification/b61.md`。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

`miss_dict` 逐条判因不在本单（另单），本单不动词库、不写词库结论。

## 交付物

`docs/verification/b61.md`，`## 3. 原始输出` 逐条贴原文，不手抄：

- `./scripts/build.sh` 末尾 8 行；
- full：`commits=`、`events=`、`miss_parse=…` 三行；
- holdout 0.2 与 base 各自的 `commits=`、`events=` 两行；
- `--report` 里 `sigjiao` / `doujais` / `dygwei` 三行（`full_rank` 按判据）；
- 两份 tsv 的绝对条数统计（`awk -F'\t'` 数 `$7=="0"` / `$7>=0 && $7<=2` / `$7=="-1"`，命令与输出一起贴）；
- `--report-diff`（main 侧 tsv vs 本单）末行，含 `worse=` / `better=` / `moved=` / `moved_out_of_top3=`；
- p99 配对 6 行原文（本单 3 次 + main 3 次）；
- `./build/huixin-probe --cases tests/correction/cases.tsv` 与 `./build/huixin-session-probe --cases tests/session/cases.tsv` 的末行；
- `./scripts/build.sh --deb` 的包名一行 + `./scripts/check-deb.sh` 末行。

`## 4. 结论` 按判据表逐条填实测值，必须与 §3 一致；放弃 `sigjiao` 时单独写一段说明。

## 预算

最多 8 轮，构建最多 4 次（含 main 侧对照构建）。**30 分钟内必须有一次非空白的 `src/` 改动**：
先 `git show af9393c` 把现成实现抄进来，再按 p99 收。第 4 轮前构建一次并跑完整回放；第 6 轮前文档写完。
到预算没做到就停，把实测数字写进文档，不硬撑。
