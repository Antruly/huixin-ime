你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/M9.md`、`docs/verification/m9d.md`、
`docs/verification/b8.md` 的 §6、`scripts/check-deb.sh`。

closes: no

# 任务：M9 收口——在当前 main 复测硬指标，写 `docs/verification/m9.md`

## 已核实（2026-12-09 09:30，main `0c376cf`，VERSION 0.1.41，别再重测、别推翻）

本机实测原始输出如下，直接搬进文档即可，但**提交前要在你自己的分支上再跑一遍**确认没漂：

```
$ ./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-final-weights
weights=2167 weights_skipped=0 bad_lines=0 ngram=4241 ngram_bad_lines=0

$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
commits=2727 top1=0.772 top3=0.948 mrr=0.861 avg_rank=0.530 miss=104

$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-final-weights
commits=2811 top1=0.967 top3=0.995 mrr=0.982 avg_rank=0.052 miss=20
miss_parse=11 miss_dict=9 miss_truncated=0

$ ./build/huixin-replay ... --mode full --weights-dir build/m9-final-weights --holdout 0.2
rebuilt_weights=1048
commits=545 top1=0.881 top3=0.963 mrr=0.924 avg_rank=0.325 miss=15
```

#53 的硬指标 `top1>=0.85 top3>=0.95 avg_rank<=0.35 miss<=54`、留出段 `top1>=0.80`
在 full 口径上全部满足；`base` 只作无权重对照，不参与达标判定。

## 改什么

只新增 **`docs/verification/m9.md`** 一个文件。不碰 `src/`、`data/`、`assets/`、`CMakeLists.txt`，
不动 `VERSION`（纯文档交付，CI 的 version-bump 不要求）。

文档结构（照 `docs/verification/m9d.md` 的写法）：

1. **§1 口径**：语料路径、分母怎么算（`commits` 随日志增长，不写死）、`base` 与 `full` 的区别、
   `--weights-dir` 只在 full 生效、留出集怎么切（按时间 80/20）。
2. **§2 命令**：逐条可复制的命令，路径只用仓库内相对路径或 `~/.local/share/qingjian/...`。
3. **§3 原始输出**：导入、base、full、holdout、`./build/huixin-session-probe --cases tests/session/cases.tsv`、
   `./build/huixin-perf-probe`（要 p99 行）、`./scripts/check-deb.sh build/*.deb`（要 `total=` 行）
   各一段代码块，原样贴，不许改写数字。
4. **§4 指标对照表**：#53 每项指标 / 阈值 / 实测 / 结论，逐项一行。
5. **§5 已知限制**：`miss=20` 的构成（`miss_parse=11` `miss_dict=9`）、
   holdout 段 top1 0.881 与全量 0.967 的差距来源（样本量 + 重建权重），不美化。
6. **§6 留给人工**：真机验收清单（装 deb、重启会话、实际打一段字看候选顺序），
   并列出 `docs/verification/b8.md` §6 里四个按钮「只有条上反馈、没有真正上屏」的降级——
   这一条要人决定改需求还是换方案，写清楚，不要替人拍板。

## 硬要求

- 文档里**不得出现**会话缓存目录（`/tmp/...`、带工具名的路径）；测试命令要么内联，要么脚本已入库。
- **不许新增临时脚本**凑证据；需要多步就写成代码块里的多行命令。
- 不写「应该」「大概」；每个数字后面都要能指到上面某段原始输出。
- PR 正文：标题 `docs(m9): 收口复测与验收记录`，正文贴构建日志末尾 + §3 的原始输出整段，
  `Refs #53`（**不要**写 `Closes #53`，阶段 issue 由人做完真机验收再关）。
- 提交署名 `zhuweiye <61441059+Antruly@users.noreply.github.com>`。
