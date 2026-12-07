你在仓库 ~/dev/huixin-ime 里工作。先读 AGENTS.md、`.github/issues/M9.md`（阶段 issue #53 全文）、
`docs/verification/m9b.md`（本轮基线）、`docs/PLAN.md` 的 3.5 节。

# 任务：M9-c 收口 avg_rank（0.494 → ≤0.35）

closes: no

M9-b 已合入（`VERSION=0.1.15`）。本机实测基线（`./scripts/build.sh` 后，同一份日志
`~/.local/share/qingjian/records/input-log.jsonl`，3663 行，md5 `a7bdb9aa06c2365fe7f8630c4e2e80e1`）：

| 口径 | 结果 |
|---|---|
| `--mode base` | `commits=2797 top1=0.754 top3=0.925 avg_rank=0.965 miss=139` |
| `--mode full --weights-dir build/m9-weights` | `top1=0.949 top3=0.971 avg_rank=0.494 miss=139` |
| miss 分桶 | `miss_parse=82 miss_dict=57 miss_truncated=0`（另有 `miss_parse_decodable=2`） |
| `full --holdout 0.2` | `top1=0.847 top3=0.925 avg_rank=0.939 miss=30` |
| `full --holdout 0.2 --exclude-known` | `evaluated=199 top1=0.676` |
| `huixin-perf-probe` | `p99=1.96ms` |

阶段 #53 的目标：`top1>=0.85`（已过）、`top3>=0.95`（已过）、`avg_rank<=0.35`（**0.494，差**）、
`miss<=54`（**139，差**）、留出段 `top1>=0.80`（0.847，已过）。

**本单只修 `avg_rank`**。miss 单独一单（M9-d），这里不要动候选上限、不要补词、不要改留出段语义。

## 要交付的

1. **先看 rank≥5 的尾部，再动手**。top1 0.949 而 avg_rank 0.494，说明名次总量集中在少数排到十几名的目标上。
   `tools/replay.cpp` 已有 `HUIXIN_DEBUG_MISS` 环境变量；照同样的做法加一个尾部样本的调试开关
   （或扩展现有 `--report`），把 full 口径下 rank≥5 的行导出来：

   ```bash
   HUIXIN_DEBUG_RANK=1 ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
       --mode full --weights-dir build/m9-weights 2> /tmp/m9c-tail.tsv
   ```

   每行至少带 keys、text、名次；按「原文=输入串 / 串长 / 名次」计数，写进
   `docs/verification/m9c.md`（原始输出与计数，不写结论式感想）。

2. **只改尾部**。按最大一档修候选追加或排序，头部顺序不要动（top1 已经很稳）。
   改动要能单独回放：前后同一条命令的输出差异贴进文档。

3. **不许对着留出段调参**，也不许改 `--holdout` / `--exclude-known` 的语义或切分比例。

## 允许改动的文件

`src/**`、`tools/**`、`tests/replay/**`、`docs/verification/m9c*.md`、`CMakeLists.txt`、
`VERSION`（第三位 +1，从当前 main 的值加 1，不要写死）。

**不要**动 `tests/session/cases.tsv`（15 条必须保持全过）、`data/`、`scripts/`、`.cc/`、`.github/`。

## 已核实事实（别重新探）

- 构建：`./scripts/build.sh`；打包：`./scripts/build.sh --deb`（本机走 `~/.local/opt/huixin-deps/usr`）。
- 权重：`./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace`
  → `weights=2167 ngram=4241`；`--weights-dir` 只在 `--mode full` 生效。
- 留出段的权重只从切分点之前的 commit 重算，磁盘权重不参与；这条语义不许改。
- bigram 现在只在 `full` 且不切留出段时接（`tools/replay.cpp`），留出段因此不含上下文特征。
- 探针：`./build/huixin-session-probe --cases tests/session/cases.tsv` 在 main 上 15/15。
- 单字候选上限 20：`huixin-probe --keys jian` 的前 20 条里没有「检」。这是候选覆盖问题，
  别拿它当 M9-c 的验收用例。

## 做法约束（上一单在这里翻车）

上一单整个运行期都在读头文件和算数据，工作区一次改动都没有，最后什么都没交。这一单按下面的顺序做：

- 前 20 轮内必须有一次源码改动落到工作区，并跑一次 `./scripts/build.sh`。
- 不整份读头文件、不整份读日志：先 `grep -n` 定位，再只读相关 40 行。
- 单条命令输出超过 100 行就重定向到文件，再看片段；不要把整份数据读进上下文。
- 每 20 轮做一次 `git status` + 构建；可编译的改动不要攒到最后。

## 验收（原始输出写进 `docs/verification/m9c.md`，PR 正文贴摘要）

```bash
./scripts/build.sh
./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2 --exclude-known
./build/huixin-session-probe --cases tests/session/cases.tsv
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
```

本单硬指标：

- `full` 的 `avg_rank` ≤ 0.35；
- `top1` ≥ 0.949、`top3` ≥ 0.971、`miss` ≤ 139（三条都不许回退）；
- 留出段 `top1` ≥ 0.847（`--exclude-known` 的那一档 ≥ 0.676），只许升不许降；
- 探针 15/15，`p99` ≤ 8ms。

任何一条没达到就是没做完。阶段 issue #53 的硬指标全部达标后再关，本单不关它。

## 预算

90 轮。不要写 `/tmp` 原型；要试就直接改 `src/` 或 `tools/` 再跑探针。连续两轮无改动就停并报卡点。

## 硬规则

C++20、4 空格、无制表符；禁止 `fcitx5` / `dpkg -i` / `apt` / `systemctl`；不要 commit/push/开 PR/关 issue。
