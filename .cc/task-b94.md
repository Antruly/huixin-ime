# 任务：相邻换位补读被整串碎片挡住——tognc → 通常（b94，Refs #467）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节与 `.cc/TEMPLATE.md`。

## 背景

b93 合入后（`origin/main` = `VERSION 0.3.6`）重跑 holdout，588 行里只剩 3 条 `full_rank=-1`，
其中 `tognc → 通常` 是相邻换位：`tognc` 交换 `g`/`n` 就是 `tongc`，而 `tongc` 首条正是目标。
换位补读的代码路径存在，但目标一条都没进候选表。本单只追这一条，判清它在哪一步掉队并落地一处通用修正。

## 已核实事实

- 同一份日志、`--mode full --holdout 0.2`、不带 `--weights-dir` 的报表（`/tmp/rev591-cur.tsv`，
  589 行含表头）第 348 行：
  ```text
  tognc	tong'c	通常				-1	1	0	0	0.000
  ```
  同表只剩 `tognc`、`xuxy`、`bushi` 三条 `full_rank=-1`（`xuxy`/`bushi` 不在本单范围，见「不许」）。
- `origin/main` 构建后 `./build/huixin-probe --keys tognc | head -5`：
  ```text
  0	tognc	correction=false	rule=mixed	source=tognc
  1	它哦概念车	correction=true	rule=-	source=tognc
  2	童年次	correction=true	rule=segment	source=tognc
  3	同内侧	correction=true	rule=segment	source=tognc
  4	童年粗	correction=true	rule=segment	source=tognc
  ```
  全表 61 条里 `grep 通常` 为空——不是靠后，是没有。
- 对照（同一二进制）`--keys tongc | head -3`：
  ```text
  0	通常	correction=true	rule=-	source=tongc
  1	同侧	correction=true	rule=segment	source=tongc
  2	同此	correction=true	rule=segment	source=tongc
  ```
  `--keys tong'c | head -3` 也是 `0 通常`。目标在词库、在切分路径都能解出，只有换位串取不到。
- 相关代码（`src/core/pinyin_core.cpp`）：
  - `:2076-2113` 冷启动换位补读：`swapWorth` 由 `!isValidPinyin(decodeKeys)` 时
    `topSpellExcess(results[0], decodeKeys) >= kSwapMinExcess(2)` 触发，逐个 `std::swap(swapped[i], swapped[i+1])`
    且要求 `isValidPinyin(swapped)`；`tognc` 的第 (2,3) 对换出来就是合法全拼 `tongc`。
  - `:2114-2125` 「规则修正只是猜测」：`hasCorrectionTop` 且 `correctionTop` 与
    `results[0].score()` 相差不到 `kCorrectionMargin(3.0)` 时 `cache_.clear()`。
  - `:2392-2420` 换位块落位：`blocks` 按整句分排序后插进 `fresh`；`:53 kMaxCandidates=20`。
  - `:2126-2139` 混输判定：`!isValidPinyin(decodeKeys)`、无分隔符、非显式敲错、非系统缩写时 `mixedHit`，
    混输条目文本就是原串 `tognc`，故第 1 条是原串回声。
- 当前 `VERSION` = `0.3.6`，开工按当时 `origin/main` 核对基数，第三位 +1。

## 要做

1. 判因，逐条给出可复现证据（不猜）：
   - `swapReadings` 在 `tognc` 上到底有没有装进 `tongc`（加临时调试打印或单测都行，收尾删干净）；
   - 若装进去了，是 `:2114-2125` 的 `cache_.clear()`、`kMaxCandidates=20` 的名额，还是
     `:2392` 之后的落位把块挤掉；
   - 若没装进去，`swapWorth`/`isValidPinyin`/`topSpellExcess` 哪个判据挡住了 `tognc`。
   判因结论写进 `docs/verification/b94.md` §2，一档一行，带命令与原始输出。
2. 按判因落**一处**通用改动，让敲错串的相邻换位读法能进候选表并排到第 1：
   `--keys tognc | head -3` 首条必须是 `通常`。改动不许认具体键串、不许给 `tognc`/`通常` 加特判。
3. 保持既有正例逐字节不变：`vim`、`Vim`、`npm`、`hello`、`nihaovim`、`vimnihao` 首条不动，
   `huixin-mixed-probe` 仍 14/14；`jeiduan`/`zuiyoi`/`zhidign`/`issue`/`antruly` 落位不变。
4. 若判因落在混输落位（`:2126` 之后），只许照 b93 的 `yieldFirst` 判据加宽让位条件，
   不许改混输判定、切分门槛、`kMixedHoldScore` 以外的打分；其余路径一行不动。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `xuxy`、`bushi` 两条（不在本单）；不改 `tests/` 既有期望；不动词库、权重、UI；
  不跑 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不动 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；署名只用 `zhuweiye`。

## 交付物

- `src/core/pinyin_core.cpp`（必要时 `src/core/correction.cpp`）一处通用改动；
- `docs/verification/b94.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `--keys tognc | head -5`、`--keys tongc | head -3` 改后原始输出；
  - `huixin-mixed-probe` 与 `huixin-key-probe`/`huixin-split-probe` 汇总行；
  - 改动前后两份 holdout `--report` 整行（`commits=` 行）与 `--report-diff` 逐行；
  - `./scripts/build.sh` 末尾 8 行、`--deb` 产物名、`check-deb` 汇总、`check-core-purity` 行；
- `## 4. 结论` 逐条核对：`tognc` 首条 `通常`；holdout `full_rank==0` 512→≥512、`<=2` 544→≥544、
  `avg_rank` 不升、逐行 `worse=0`；混输正例 14/14；`p99` 三轮最差 ≤ 8.00 ms（同机空闲）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 90 轮，构建最多 3 次。第 10 次 Bash 前先建 `docs/verification/b94.md` 骨架（节标题 + 口径写满），
第 2 次构建前必须有可编译改动落地；预算用完没做完就停，把现状写进文档，不硬撑。
