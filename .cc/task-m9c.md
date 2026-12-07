你在仓库 ~/dev/huixin-ime 里工作。先读 AGENTS.md、`.github/issues/M9.md`（阶段 issue #53 全文）、`docs/verification/m9b.md`（本轮基线）、`docs/PLAN.md` 的 3.5 节。

# 任务：M9-c 收口阶段硬指标（miss 139 → ≤54、avg_rank 0.494 → ≤0.35）

closes: no

M9-b 已合入（0.1.14），B1 缺陷也修了（0.1.15）。本机实测基线（`scripts/build.sh` 后，同一份日志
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

## 要交付的

1. **先出 miss 明细，再动手**。`tools/replay.cpp` 已有 `HUIXIN_DEBUG_MISS` 环境变量，会按桶打印
   `miss_parse / miss_dict / miss_truncated` 的 `keys` 与 `text`。跑一次：

   ```bash
   HUIXIN_DEBUG_MISS=1 ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
       --mode full --weights-dir build/m9-weights 2> /tmp/miss.tsv
   ```

   把 139 条按「串长 / 是否全拼 / 目标是不是自造词 / 目标在不在 `~/.local/share/qingjian/learning/user-words.tsv`」
   分组计数，写进 `docs/verification/m9c-miss.md`（只贴原始输出与计数，不写结论式感想）。

2. **按最大一档修**。
   - `miss_dict`（57）：目标词词典里没有。只允许用 `user-words.tsv`（21 行）与 `user.tsv` 补词，
     不许手写词表、不许把评测段的 `(keys,text)` 灌进词库或权重。
   - `miss_parse`（82）：`Corrector::isValidPinyin` 判死的串。其中只有 2 条宽口径解码有目标，
     说明绝大多数是真的切不出音节（简拼、英文、误触）。先看明细再决定是补纠错规则还是接受
     （接受就在文档里写明这档要占多少 miss，别假装修好了）。
   - `miss_truncated` 现在是 0，别再动候选上限，改了只会让 `avg_rank` 变差。

3. **`avg_rank` 0.494 → ≤0.35**。top1 0.949 而 avg_rank 0.494，说明有少量目标排得很靠后（十几名）。
   先把 full 口径下 rank≥5 的样本导出（同样用明细或加一个计数），看是长句、自造词还是简拼，
   再决定改解码还是改权重。**不许对着留出段调参**，也不许改 `--holdout` / `--exclude-known` 的语义
   或切分比例。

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

- `miss` ≤ 54，三个桶加总等于 `miss`；
- `full` 的 `avg_rank` ≤ 0.35，`top1` 不低于 0.949，`top3` 不低于 0.971；
- 留出段 `top1` ≥ 0.847（`--exclude-known` 的那一档 ≥ 0.676），只许升不许降；
- 探针 15/15，`p99` ≤ 8ms。

任何一条没达到就是没做完。阶段 issue #53 的硬指标全部达标后再关，本单不关它。

## 预算

150 轮。不要写 `/tmp` 原型；要试就直接改 `src/` 或 `tools/` 再跑探针。连续两轮无改动就停并报卡点。

## 硬规则

C++20、4 空格、无制表符；禁止 `fcitx5` / `dpkg -i` / `apt` / `systemctl`；不要 commit/push/开 PR/关 issue。
