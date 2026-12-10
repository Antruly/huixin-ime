# 任务：解析类召回——切分整句落位（b42 第 5 轮，只做名次，Refs #183）

closes: no

## 背景

第 4 轮（PR #357，已打回，分支 `task/task-b42-r4-1211050657`，commit `b36599d`）把容错切分
做出来了，构建、探针、会话用例、miss 全过：`miss_parse` 9→3，`miss` 18→12，
`miss_dict` 9→9，绝对 top1/top3 命中 2746/2808 一条没掉。

缺口只有一个：切分补出的整句一律 `push_back` 到列表尾部，救回的 6 条落在
第 21/33/35/41/43/44 名，用户翻四页也看不到 —— 等于没救。本轮**不重做切分**，
只把这些整句放到它们该在的名次上。第 4 轮代码直接取用：

```bash
git show origin/task/task-b42-r4-1211050657:src/correction.cpp > src/correction.cpp
git show origin/task/task-b42-r4-1211050657:src/correction.h  > src/correction.h
git show origin/task/task-b42-r4-1211050657:src/pinyin_core.cpp > src/pinyin_core.cpp
git show origin/task/task-b42-r4-1211050657:src/pinyin_core.h  > src/pinyin_core.h
git show origin/task/task-b42-r4-1211050657:tests/correction/cases.tsv > tests/correction/cases.tsv
```

这 5 个文件与 `origin/main` 的差异只有第 4 轮那一套，取过来等于把基础打进本轮分支。
VERSION 按开工 `origin/main` 实际值 +1（第三位），**不要**照抄分支里的 0.2.27。

## 要做

1. 让切分整句参与正常排序，而不是接尾巴。判据是 libime 句子分（`decodeInto()` 已有），
   与其他整句候选同一把尺子；同一条文本已有更靠前的候选时只补纠错标记、不重复插入。
2. 目标：6 条被救回串里 **≥5 条进前 3**：
   - `fabyu` → 发布于
   - `smde` → 说明的
   - `duoguimk` → 多轨模块
   - `jaingquang` → 景区昂
   - `fangjlai` → 放假来
   - `gogntogn` → 个哦概念图哦功能（目标文本本身是散字堆，允许仍在尾部，不计入 ≥5）
3. 落位只许动「整句候选之间的次序」，不许改学习权重、上下文加分、简拼、双拼、标点、UI。

## 验收（原始输出贴 `docs/verification/b42-r5.md`，PR 正文同贴）

```bash
./scripts/build.sh
./build/huixin-probe --cases tests/correction/cases.tsv
./build/huixin-session-probe --cases tests/session/cases.tsv
./build/huixin-key-probe --keys fabyu --keys smde     # 看名次
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --report /tmp/r5.tsv
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --holdout 0.2 --report /tmp/r5h.tsv
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
```

基线（2026-12-11 实测，`origin/main` + 第 4 轮代码未落位时的对照）：

```text
full     commits=2824 top1=0.972 top3=0.994 miss=12 miss_parse=3 miss_dict=9  abs top1=2746 top3=2808
holdout  commits=551  top1=0.869 top3=0.955 miss=10 miss_parse=8 miss_dict=2  abs top1=479  top3=526
```

| 指标 | 要求 |
|---|---|
| `huixin-probe --cases` | `total=30 pass=30 fail=0`，已有行一行不改 |
| session-probe | `total=35 pass=35 fail=0` |
| full `miss_parse` | ≤ 3（不许因落位丢掉已救回的） |
| full `miss` / `miss_dict` | ≤ 12 / ≤ 9 |
| full 绝对 top1 命中 | ≥ 2746（按 `--report` 逐行数 `full_rank==0` 的 `events` 之和） |
| full 绝对 top3 命中 | ≥ 2808（`0 ≤ full_rank ≤ 2` 之和） |
| 位移 | `origin/main` 上 `full_rank ≤2` 的行，落位后不得掉到 ≥3；位移清单条数写进文档 |
| 救回落位 | 上面 6 条里 ≥5 条 `full_rank ≤2`，逐条列名次 |
| full `top1` 比值 | ≥ 0.974（等价于 ≥2751/2824 条命中；落位做到位才可能达标） |
| holdout `top1` 比值 | ≥ 0.876（等价于 ≥483/551） |
| p99 | ≤ 8 ms |

比值门禁只在**绝对命中先达标**之后才看：两者打架时以绝对条数为准，把差值写进文档交人定口径，
不要为了凑比值把候选往前硬塞。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/pinyin_core.{h,cpp}`、`src/correction.{h,cpp}`、`tests/correction/cases.tsv`（只追加）、
  `docs/verification/b42-r5.md`、`VERSION`。
- 不许把具体输入串、具体词写进排序代码；不许对评测集调参。
- 仓库外一次性脚本、`/tmp` 下的 python 分析一律不算交付。
