你在仓库 ~/dev/huixin-ime 里工作。先读 AGENTS.md、`.github/issues/M9.md`（issue #53 全文）与 `.cc/task-m9d-r2.md`。

# 任务：M9-d 三轮：沿用已核代码，补验收文档与口径说明

closes: no

PR #85（commit `0608cc4`）的代码审查已核过：构建、deb、探针、排序指标全部达标，唯一缺的是
验收文档，因此那一版被关掉、由本单重开。**不要重写实现**，按下面顺序把已核代码搬到新分支再补文档。

## 一、搬代码（照做，不要重新设计）

```bash
git switch -q main && git pull -q
git switch -q -c <supervisor 给的分支名>
git checkout 0608cc4 -- src/ tools/ VERSION
git status --short
```

搬完 `git diff --stat` 应与下面一致，不一致先停下来报告：

```
 VERSION                |   2 +-
 src/global_learner.cpp |  46 ++++++
 src/global_learner.h   |   7 ++
 src/huixin.cpp         |   7 ++
 src/pinyin_core.cpp    |  19 +++
 src/pinyin_core.h      |   6 ++
 src/session_rank.h     |   4 ++
 tools/replay.cpp       | 116 ++++++++++++---
```

`VERSION` 必须是 `0.1.17`（只动第三位）。不要动 `tests/`、`data/`、`scripts/`、`CMakeLists.txt`。

## 二、补文档（本单真正的交付物）

1. `docs/verification/m9d.md`：自己把下面命令重跑一遍，贴**原始输出**，并同时列新旧两套口径。

   ```
   base    commits=2727 top1=0.772 top3=0.948 avg_rank=0.530 miss=104  miss_parse=74 miss_dict=30 miss_truncated=0
   full    commits=2811 top1=0.967 top3=0.995 avg_rank=0.053 miss=20   miss_parse=11 miss_dict=9  miss_truncated=0
           raw=97 hit=97   other=8 hit=3
   holdout 0.2            commits=545 top1=0.881 top3=0.963 avg_rank=0.325 miss=15
   holdout --exclude-known skipped_known=388（0.661） evaluated=199 commits=171 top1=0.719 top3=0.895
   session-probe          total=15 pass=15 fail=0
   perf-probe             p99≈1.88ms
   ```

   上面是审查在 `0608cc4` 上的实测，用来对账；你自己重跑的数与它不一致就照实写并说明差异。
   旧口径（PR #83 那一版重跑）作对照：`commits=2881 miss=55 miss_dict=36 miss_parse=19`，
   并写清两套分母不同，不能只贴比例。

2. `docs/verification/m9d-miss.md`：贴 `HUIXIN_DEBUG_MISS=1` 的三桶明细原文与计数
   （`miss_parse=11 / miss_dict=9 / miss_truncated=0`，加总 20），以及 `raw=97 hit=97`、`other=8 hit=3`。

3. `docs/verification/m9d.md` 里加一节「口径」，逐条写清：

   - `raw`：回车原样上屏，引擎直接 `commitString(keys)`，进 `raw/raw_hit`，不进 commits、不计 miss。
     实测日志 `source=raw` 97 行，`text==keys` 97/97。
   - `english` / `emoji`：另一套候选通道，单列 `other=N hit=N` 计数，不进 commits、不计 miss。
   - **`word`：词候选上屏，走正常拼音候选列表，因此仍进 commits / miss。**
     `.cc/task-m9d-r2.md` 第一节把 `word` 与 english/emoji 并列写成 other 是笔误；
     日志里 `source=word` 有 2766 行，按 other 处理会把分母抽空。这条判断要写进文档。
   - `sentence` 与没有 `source` 的老行：保持原样进 commits / miss。

## 三、验收命令

```bash
./scripts/build.sh
./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2 --exclude-known
HUIXIN_DEBUG_MISS=1 ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights 2> build/m9d-miss.tsv
./build/huixin-session-probe --cases tests/session/cases.tsv
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
./scripts/build.sh --deb && ./scripts/check-deb.sh build/huixin-ime_*.deb
```

## 预算

80 轮。前 15 轮内完成搬代码并跑通一次 `./scripts/build.sh`；单条输出超过 100 行就重定向到文件。

## 硬规则

禁止 `fcitx5` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`；不要 commit/push/开 PR；
不改已有用例的期望值；文字里不出现工具名；PR 正文写 `Refs #53`，不写 `Closes`。
PR 正文必须贴 `docs/verification/m9d.md` 的摘要数字与 `check-deb.sh` 的 `total=` 行。
