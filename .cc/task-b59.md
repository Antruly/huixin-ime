# 任务：三条 -1 键的机制取证（task-b59，closes: no）

Refs #183。只交证据与改点建议：不改候选生成、不改打分、不动 `tests/`。
本单的产出是下一单的输入。

## 背景

b55-r3 加了「解析类两路前置」后，full 侧 `miss_parse` 从 9 降到 3，但
`--report` 的 `full_rank` 里还有三条键是 `-1`：`sigjiao→四个角`、`doujais→都就爱上`、
`dygwei→第一个为`。b55-r4 试过补，b58 把落位从自己身上摘掉了：没有人说清楚这三条
到底卡在哪一步。没有归因就再改一轮排序，只会像 b55-r3 那样把 `top3` 和 `p99` 一起赔进去。

## 已核实事实

- full 回放（`e963380` worktree 实测）：`commits=2824 top1=0.974 top3=0.996 miss=12`、
  `miss_parse=3 miss_dict=9`。三条目标键在 `--report` 里 `full_rank=-1`，即候选里根本没有目标文本。
- 同一批另外六个目标键的名次：`smde→说明的` 34、`jaingquang→景区昂` 29、
  `gogntogn→个哦概念图哦功能` 5。
- 相关代码：`src/pinyin_core.cpp` 的 `appendSegmentCandidates()`（1483 行，切法循环）、
  `appendLooseCandidates()`（1606 行附近，宽解）、`frontLoad` 判定（1132 行）、
  `decodeWide()`（588 行）；`src/correction.cpp` 的 `Corrector::segments()`（切法生成）。
- 现有诊断：`tools/replay.cpp:853` 有 `HUIXIN_DEBUG_RANK=1`，把名次在尾部（≥5）的行导到 stderr。
  但这个开关只给「已有名次」的事件，`-1` 的事件没名次，看不到候选内容——这就是本单要补的缺口。
- `--report` 的 tsv 列：键、目标文本、`full_rank` 等，按事件一行。

## 要做

1. **先取证，不改行为。** 给 `-1` 事件加一个默认关闭的诊断（环境变量开启，例如
   `HUIXIN_DEBUG_MISS=1`），打印：所有切法、每种切法 decode 出的前 5 条候选文本与分数、
   候选总数、目标文本是否在其中、宽解 n-best 是否召到、rerank 之后的位置。
   同一串只打一次。
2. **跑一遍 full 回放**，只抓这三条键的诊断输出，原文（不删减、不手抄）贴进文档。
3. **判定类别。** 每条键归到一类并给依据行：切法没覆盖 / 候选名额被挤掉 /
   宽解没召到 / rerank 压到候选之外 / 解码器本身不含该词 / 其它。
4. **给改点。** 每条写一句「改哪个函数、加什么条件、会不会牵动 `top3`」；
   不许写死键值（不许把键或目标文本写进表、常量或 `if (keys == …)`）。
5. 诊断代码交付前删干净：最终 diff 里不许出现任何 `pinyin_core` / `replay` 的改动。

## 不许

- 不改候选生成、不改 `rerank()` 打分、不动学习权重表与 `tests/`、不动 UI / 设置。
- 不重测 holdout / base（本单只用 full 口径的 `--report`）；full 回放最多 2 次。
- 不做针对性特判，不把三条键写进任何数据表。
- 不写仓库外的一次性脚本（诊断走代码里的环境变量）。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 最终 diff 只许有 `docs/verification/b59.md`（诊断临时改的 `src/` 必须还原）。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `docs/verification/b59.md`：
  - `## 3. 原始输出`：三条键的诊断原文、`--report` 里这三行的原文、`./scripts/build.sh` 末尾 8 行、
    `./build/huixin-probe --cases tests/correction/cases.tsv` 末行；
  - `## 4. 结论`：一张表，每条键一行——`键`、`目标`、`类别`、`依据（引用 §3 哪几行）`、
    `建议改点`、`对 top3 的影响`；表下面写「下一单的最小改动集」，三行以内。
- 结论必须能独立看懂：下一单只读这份文档就能动手，不需要再翻日志。

## 预算

最多 6 轮，构建最多 2 次（一次带诊断跑回放，一次还原后确认构建绿）。
第 3 轮前必须拿到三条键的诊断输出；第 5 轮前文档写完。到预算没做到就停，
把已拿到的原始输出贴进文档，写明缺哪条。
