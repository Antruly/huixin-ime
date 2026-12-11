# 任务：M9 收口复核（task-b56，Refs #53 / Refs #183）

closes: no

## 背景

M9 只剩两条阶段口径要人拍板：#53 的排序指标与 #183 的解析类召回。b55 正在做最后一项召回
（切分串当首选通道）。收口前需要一份**可复核的核账单**：按两个 issue 写死的门槛，在同一份
真实语料上逐项跑出数字、逐项打勾或打叉，写清未达标项的差距。本单只出文档，不改代码。

## 已核实事实

- 开工时 `origin/main` 的 `VERSION` 是 `0.2.37`（#408 合入后）。本单不改 VERSION。
- b55 已在 12:03 起跑（分支 `task/task-b55-*`）。本单要**等开工时 main 上已有 b55 的代码**
  再跑数字：若 `src/correction.cpp` 里没有 `segments()`，在文档里写明「复核基于未含 b55 的 main」
  并照旧跑，别自己实现切分。
- #53 的硬门槛（issue 正文，events 全量口径，分母随日志增长、不写死）：

  ```text
  full events: top1_all >= 0.82  top3_all >= 0.92  avg_rank_located <= 0.35  miss <= 54
  holdout:     top1_all >= 0.80（按时间前 80% 学习、后 20% 评测）
  ```

  另：#53 要求 `huixin-session-probe --cases tests/session/cases.tsv` 全过、`p99 <= 8 ms`、
  冷启动从零导入 `huixin-import` 耗时 <= 3 秒。
- #183 的门槛（issue 正文，commits 口径）：`miss <= 14`、`miss_parse <= 5`、`top1 >= 0.967`、
  `top3 >= 0.995`、`holdout top1 >= 0.881`、`p99 <= 8 ms`。
- 本机磁盘权重在 `build/m9-weights`（只在主工作区，gitignore）。`--mode full` 必须指到这里，
  指到空目录会塌到 `commits≈2770 top1≈0.791`，不是 main 坏了。
- 复核命令（原样执行，`export TMPDIR=/tmp` 后再跑）：

  ```bash
  ./scripts/build.sh
  ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --mode full --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights
  ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --mode full --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights --holdout 0.2
  ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
  ./build/huixin-session-probe --cases tests/session/cases.tsv
  ./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
  ```

## 要做

1. 建 `docs/verification/b56.md`，`## 3. 原始输出` 一节逐条贴上面六条命令的**原始输出**
   （`commits=` / `events=` / `total=` / p99 行，不许改写数字）。
2. 第 2 节放两张核对表：上表 #53、下表 #183，每行写「门槛 / 实测 / 通过与否」，
   实测值直接来自第 3 节，不许手抄别处。
3. 未达标的门槛要写出差距（差几个事件、差多少比率），并列出 `HUIXIN_DEBUG_MISS=1` 的
   full miss 清单（keys → 目标文本 → 归类），说明属于哪一类。
4. 第 4 节给结论：两条 issue 是否已达完成定义；未达标的，写清是哪一档（排序/召回/性能）
   与建议的下一单范围（一句话，不展开实现）。
5. 冷启动导入耗时：用 `time ./build/huixin-import --from ~/.local/share/qingjian/learning
   --to /tmp/b56-weights` 跑一次并贴 `real` 行；跑完删掉临时目录。

## 不许

- 不改任何代码、`VERSION`、`tests/`、`data/`；本单 PR 只允许 `docs/verification/b56.md`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不做仓库外的一次性脚本或 /tmp 分析脚本；只用 `./build/*` 探针与 replay 的原始输出。
- 不改别的 issue 状态、不写「建议关闭 issue」之类结论以外的东西（关不关由人定）。
- 文字、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `docs/verification/b56.md`：`## 3. 原始输出` 齐全，两张核对表逐行有实测与判定，结论一句话到位。

## 预算

最多 12 轮，构建最多 2 次。第 4 轮前 `docs/verification/b56.md` 骨架要落地，第 8 轮前六条命令
的输出全部贴进文档。预算用完就交已完成部分，不留半截表格。
