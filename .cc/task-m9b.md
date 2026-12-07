你在仓库 ~/dev/huixin-ime 里工作。先读 AGENTS.md、`.github/issues/M9.md`、`docs/verification/m9a.md`（本轮基线），以及已合并的 M9-a 代码（`tools/replay.cpp` 的 `--holdout` / `--exclude-known`）。

# 任务：M9-b 补候选 + 上下文（排名往上走，评测口径一个字都不许动）

closes: no

M9-a 把评测做对了。本机实测基线（同一份日志，2925 条 commit）：

| 口径 | 结果 |
|---|---|
| `--mode base` | `commits=2726 top1=0.538 top3=0.669 avg_rank=3.353 miss=199` |
| `--mode session` | 与 base 逐项相同（`top1=0.538 avg_rank=3.352`）→ 会话信号没进重排 |
| `--mode full --weights-dir build/m9-weights` | `top1=0.745 top3=0.915 avg_rank=0.638 miss=199` |
| `full --holdout 0.2` | `commits=535 top1=0.647 top3=0.733 miss=50` |
| `full --holdout 0.2 --exclude-known` | `evaluated=204 top1=0.489 miss=30` |
| `huixin-perf-probe` | `p99=1.91ms`（还有余量） |

`miss=199`（6.8%）是最大缺口：目标词根本不在候选里，怎么排都排不出来。本单只做两件事：**把 miss 压下来**、**把上下文/会话信号真的接进重排**。

## 要交付的

1. **miss 分桶**：replay 现在只有 miss 总数。先按原因分开打印，至少三类：
   - `miss_parse`：`Corrector::isValidPinyin` 为 false，整串切不出音节；
   - `miss_dict`：解析通过，但词典/词库里没有这个目标词；
   - `miss_truncated`：解码结果里有这个目标词，但被 `kPerVariantCandidates=5` / `kMaxCandidates=20` 截掉。
   打印形如 `miss_parse=N miss_dict=N miss_truncated=N`，三者加总必须等于 `miss`。先把数字看清，再决定动哪一档。

2. **补候选**：按分桶结果处理最大的一档。
   - 截断类：提高每变体候选数或总上限，或按音节边界派生子串补齐；不许只给整句首选。
   - 解析类：查纠错层（M3）规则在 replay 路径上为什么没生效，修好。
   - 词典类：只允许用 `user-words.tsv`（21 行）补自造词，不许手写词表、不许塞评测段数据。
   不许改 libime 源码（阶段 issue 明确不在范围）；`PinyinDecoder::decode(lattice, graph, nbest, ...)` 的 nbest 参数先读头文件确认能不能用。

3. **上下文接上或明确不接**：`user-ngram.tsv`（3881 行）现在没有任何消费方。二选一：
   - 接成重排特征（权重可调，但**不许对着留出段调参**），replay 打印可核对的命中计数（如 `bigram_hits=N`）；
   - 不接，就在 `docs/verification/m9b.md` 写明为什么（要有数字或调用链证据），且 import 不许新增 ngram 产物。
   不许留死数据。

4. **让 session 真的区别于 base**：两者现在逐项相同。查清 replay 的 retype/retract 有没有进 session 学习、证据门限是否把证据全滤掉、`select` 是否被调用、`globalWeight` 是否为 0。修好后 replay 要打印会话证据计数，并且和 base 的差异可复现。

## 允许改动的文件

`src/**`、`tools/**`、`tests/replay/**`、`docs/verification/m9b.md`（只写验收原始输出）、`CMakeLists.txt`、`VERSION`（→ `0.1.13`）

**不要**动 `tests/session/cases.tsv`、`data/`、`scripts/`、`.cc/`、`.github/`、`docs/`（除 m9b.md）。

## 已核实事实（别重新探）

- 构建：`./scripts/build.sh`；打包：`./scripts/build.sh --deb`（本机走 `~/.local/opt/huixin-deps/usr`）。
- 日志：`~/.local/share/qingjian/records/input-log.jsonl`，3650 行、2925 条 commit；切分点 `2026-12-07T02:05:40+08:00`，学习 2340 / 留出 585。
- 权重：`./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace` → `weights=2164`；`--weights-dir` 只在 `--mode full` 生效。
- 留出段权重只从切分点之前的 commit 重算（`rebuilt_weights=1046`），磁盘权重不参与；这条语义不许改。
- 探针：`./build/huixin-session-probe --cases tests/session/cases.tsv` 在 main 上 13/13。
- 留出段 585 条里 381 条的 `(keys,text)` 在学习侧出现过，这是真实重复，不是泄漏；`skipped_known_ratio=0.651` 不要试图用改切分比例往下压。

## 验收（原始输出写进 `docs/verification/m9b.md`，PR 正文贴摘要）

```bash
./scripts/build.sh
./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode session
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2 --exclude-known
./build/huixin-session-probe --cases tests/session/cases.tsv
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
```

本单硬指标：

- `miss` ≤ 160（基线 199），分桶加总等于 miss；
- `full` 的 `top1` ≥ 0.78（基线 0.745），`top3` 不低于 0.915，`avg_rank` 不高于 0.64；
- 留出段不退化：`--holdout 0.2` 的 `top1` ≥ 0.647，`--holdout 0.2 --exclude-known` 的 `top1` ≥ 0.489；
- session 证据路径有可核对计数（>0 或写明这份日志里为何为 0），且与 base 的差异可复现；
- `p99` ≤ 8ms，探针 13/13。

阶段硬指标（full top1≥0.85、留出段≥0.80、miss≤54）本单不要求一次到位，留给 M9-c；但**上面任何一条没达到就是没做完**。所有数字只许因算法变化上升：不许改 `--holdout` / `--exclude-known` 的语义、不许改切分比例、不许动用例、不许把评测段数据混进学习侧。

## 上一轮复核结论（PR #66 / 4a07b99，已关，勿从零重写）

分支 `origin/task/task-m9b-1207204241` 上的 4a07b99 能构建、部分达标，**先 cherry-pick 复用**再补缺项。

已过（保留）：miss 分桶 `miss=155 miss_parse=98 miss_dict=57 miss_truncated=0`；会话信号
`retype=155 retract=13 split=0 evidence_peak=19`，session 已区别于 base；候选名额改动让
full 到 `top1=0.926 top3=0.961 avg_rank=0.488`；探针 13/13；p99≈2.3ms。

必须补：
1. `full --holdout 0.2 --exclude-known` 在快照（3663 行，md5 `a7bdb9aa06c2365fe7f8630c4e2e80e1`）
   上是 `evaluated=199 top1=0.473`，低于本单门槛 0.489；同快照 main 为 0.494。这档只许升不许降，
   且不许靠改切分比例或 `--exclude-known` 语义。
2. 缺 `docs/verification/m9b.md`：九条命令的原始输出写进去，附日志行数、md5 与跑的时间。
3. 工作项 3 完全没做：`grep -rn ngram src tools` 为空，`huixin-import` 不产 ngram 产物。
   「接成重排特征」或「写明不接的理由」二选一，必须有证据。
4. 格式：`src/pinyin_core.cpp` 里 `bool PinyinSession::select(...) {` 与后面的 `if` 挤成一行；
   `PinyinCore::setupCorrection()` 中 `corrector_.load(...)` 之后多了两行空行。改回来。
5. PR 正文贴指标摘要：base / session / full / holdout / holdout --exclude-known / 探针 / perf 各一行。

## 预算

150 轮。不要写 `/tmp` 原型。不要重复读已经确认过的头文件。

## 硬规则

C++20、4 空格、无制表符；禁止 `fcitx5` / `dpkg -i` / `apt` / `systemctl`；不要 commit/push/开 PR/关 issue。

本单**不关 #53**（`closes: no`）：阶段 issue 等硬指标达标后再关。
