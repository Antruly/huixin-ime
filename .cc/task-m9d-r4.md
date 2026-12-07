你在仓库 ~/dev/huixin-ime 里工作。先读 AGENTS.md、`.github/issues/M9.md`（issue #53 全文）与 `.cc/task-m9d-r3.md`。

# 任务：M9-d 四轮：代码照搬，交付两份验收文档（本轮只写文档）

closes: no

## 上一轮为什么打回

PR #87（commit `530a817`）代码与指标全过，但**任务书要求的交付物一份都没交**：

- `docs/verification/m9d.md`、`docs/verification/m9d-miss.md` 不存在（`git ls-tree` 里查不到）；
- PR 正文没有验收摘要，也没有 `check-deb.sh` 的 `total=` 行；
- 代理只做了 `git checkout 0608cc4 -- src/ tools/ VERSION` + `./scripts/build.sh` 就结束。

**只搬代码不算做完。本轮没有这两个文档，就等于没做。**

## 一、搬代码（照做，不要重新设计）

```bash
git switch -q main && git pull -q
git switch -q -c <supervisor 给的分支名>
git checkout 0608cc4 -- src/ tools/ VERSION
git diff --stat
```

`git diff --stat` 必须是这 8 个文件，`VERSION` 必须是 `0.1.17`：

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

不要动 `tests/`、`data/`、`scripts/`、`CMakeLists.txt`、`docs/verification/` 以外的文档。

## 二、先落文档骨架，再跑命令（顺序不能颠倒）

搬完代码后**第一个动作**是建这两份文件，先写标题、口径一节和命令清单，再去跑命令填数字。
不允许「先跑一遍再说」。每填完一节就 `git status --short` 看一眼两个文件在不在。

### `docs/verification/m9d.md`

结构固定：

1. 数据与命令（语料 `~/.local/share/qingjian/records/input-log.jsonl`、导入目录、逐条命令原文）；
2. 原始输出（`build.sh`、`huixin-import`、base、full、holdout、exclude-known、session-probe、perf-probe、deb 与 `check-deb.sh` 的 `total=` 行），**贴原文，不改写**；
3. 「口径」一节，逐条写清：
   - `raw`：回车原样上屏，引擎直接 `commitString(keys)`，进 `raw/raw_hit`，不进 commits、不计 miss。实测日志 `source=raw` 97 行、`text==keys` 97/97。
   - `english` / `emoji`：另一套候选通道，单列 `other=N hit=N`，不进 commits、不计 miss。
   - `word`：词候选上屏，**走正常拼音候选列表，仍进 commits / miss**。`tools/replay.cpp::isOtherSource` 只认 english/emoji，就是这个理由；`.cc/task-m9d-r2.md` 把它与 english/emoji 并列是笔误，日志 `source=word` 有 2766 行，按 other 处理会把分母抽空。
   - `sentence` 与没有 `source` 的老行：保持原样进 commits / miss。
   - 新旧两套分母不同：旧口径 `commits=2881 miss=55 miss_dict=36 miss_parse=19`，新口径去掉 raw/other 后是另一套，不能只贴比例。
4. 与 #53 硬指标逐条对照一行。

### `docs/verification/m9d-miss.md`

贴 `HUIXIN_DEBUG_MISS=1` 的三桶明细原文与计数（`miss_parse / miss_dict / miss_truncated` 加总等于 miss），
以及 `raw=97 hit=97`、`other=8 hit=3`。

## 三、验收命令（全部要出现在 m9d.md 里）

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

审查在 `530a817` 上的实测（用来对账，数字不一致就照实写并解释）：

```
base    commits=2727 top1=0.772 top3=0.948 mrr=0.861 avg_rank=0.530 miss=104
        miss_parse=74 miss_dict=30 miss_truncated=0
        raw=97 hit=97   other=8 hit=3
full    commits=2811 top1=0.967 top3=0.995 mrr=0.982 avg_rank=0.053 miss=20
        miss_parse=11 miss_dict=9  miss_truncated=0
holdout 0.2  commits=545  top1=0.881 top3=0.963 mrr=0.924 avg_rank=0.325 miss=15
excl-known   skipped_known=388 skipped_known_ratio=0.661 evaluated=199
             commits=171 top1=0.719 top3=0.895 mrr=0.816 avg_rank=0.830 miss=15
session-probe total=15 pass=15 fail=0
perf-probe    p99≈1.9ms
deb           huixin-ime_0.1.17_amd64.deb
check-deb     total=25 pass=25 fail=0
```

## 四、提交前的门槛（缺一条就不许提交）

1. `git diff --stat` 里同时有 `docs/verification/m9d.md` 与 `docs/verification/m9d-miss.md`；
2. 两份文档里没有任何 `TODO` / `待填` / `（略）`；
3. 每一段原始输出都能在文档里找到对应的命令；
4. PR 正文贴 m9d.md 的摘要数字（full/holdout/miss 三桶）与 `check-deb.sh` 的 `total=25 pass=25 fail=0`。

## 预算

40 轮。前 10 轮完成搬代码 + 两份文档骨架；文档数字不齐就继续跑命令补，不要提前收尾。

## 硬规则

禁止 `fcitx5` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`；不要 commit/push/开 PR；
不改已有用例的期望值；文字里不出现工具名；PR 正文写 `Refs #53`，不写 `Closes`。
