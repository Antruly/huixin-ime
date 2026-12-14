# 任务：冷启动双读串（tuan→图案、xian→西安）解不出——允许单音节整串再拆一段（b106，Refs #527）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#527` 收尾后剩下的不是「缺键」，是**双读**：`tuan`、`xian` 整串本身就是合法音节，
解码器只按单音节出字，`tu'an` / `xi'an` 这条切法根本不进候选表，用户敲 `tuan` 想打「图案」
只能看到「团」。`fangan`→方案、`jinan`→济南 已经在第 0 条，说明缺口只落在
「整串也是合法音节」这一类，不是切分整体失效。

## 已核实事实

`origin/main = 65972cb`（`VERSION` = 0.3.18），冷启动数据根 `XDG_DATA_HOME=$(mktemp -d)`
（不带 `weights.tsv`），`./build/huixin-probe` 实测：

```text
$ ./build/huixin-probe --keys tuan      # 前 12 条，目标不在表内
0 团  1 揣  2 鏄  3 彖  4 抟  5 疃  6 湪  7 湍  8 団  9 漙  10 猯  11 剸
  → 图案 ABSENT

$ ./build/huixin-probe --keys xian      # 前 12 条，目标不在表内
0 先  1 县  2 现  3 线  4 显  5 鲜  6 限  7 闲  8 嫌  9 见  10 弦  11 仙
  → 西安 ABSENT

$ ./build/huixin-probe --dict-lookup 图案,西安,团
word=图案   single=0  forms=1  pinyin=tu'an
word=西安   single=0  forms=1  pinyin=xi'an
word=团     single=1  forms=1  pinyin=tuan

$ ./build/huixin-probe --keys "tu'an"   # 加撇号就在第 0 条
0 图案  1 途安  2 屠岸  3 凸岸
```

对照（同一冷数据根，解码器自带拆分，已达标，不要动）：

```text
$ ./build/huixin-probe --keys fangan  → 0 方案 1 反感 2 放
$ ./build/huixin-probe --keys jinan   → 0 济南 1 暨南 2 极难
$ ./build/huixin-probe --segments tuan  → count=0
$ ./build/huixin-probe --segments xian  → count=0
```

代码位置（先读再改）：

- `src/core/correction.cpp:252` `kMaxSegmentCost = 4`、`:255` `kMaxSegmentStates = 64`、
  `:259` `kSegmentSeparator = '\''`——切分候选的代价与状态上限。
- `src/core/correction.cpp:1164`、`:1185`、`:1197` 是 `CorrectionRule::Segment` 的三处产出点；
  `:750-757` 的「漏打一位」只逐位插 `a`–`z`，从不插撇号，所以 `tu'an` 这条路走不到。
- `src/core/pinyin_core.cpp:2756`、`:2837` 对 `rule=segment` 的候选有单独处理，
  改落位前必须先看这两处，否则候选造出来了也会被压下去。
- 已达标串 `fangan`/`jinan` 的 `rule=-`（解码器直出，不经过纠错），所以本轮改纠错通道不会碰到它们。

## 要做

1. 文档 §2 写清 `tuan`、`xian` 两条的候选通道与目标名次（`--keys` 原始输出，`rule=` 照抄），
   并确认 `fangan`/`jinan` 改前就是第 0 条（作为回归对照）。
2. 只改一处：在 Segment 候选生成时，对「整串是合法单音节，且能拆成两段合法音节」给出受限的
   拆分候选（`tuan` → `tu|an`、`xian` → `xi|an`），代价沿用 `kMaxSegmentCost`，
   不新增全局开关、不动 `data/`、不改权重表。
3. 保证不压过整串读音：`--keys tuan` 第 0 条仍是「团」、`--keys xian` 第 0 条仍是「先」；
   `图案`/`西安` 进前 10（至少这 2 条）。
4. 复跑 `--retype-audit`（full 与 holdout 两套语料），`moved_out_of_top3` 必须为 0，
   并在 §3.3 贴改前/改后的报表 diff 行数。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `data/`、`assets/`、`tests/` 下任何文件；不动 `weights.tsv`。
- 不为了让 `图案` 上位去调 `pinyin_core.cpp` 的 Segment 降权常数，除非 §3 里附了这次调整
  对各串名次的逐条前后对照。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/correction.cpp` 的最小改动（只此一处主逻辑）。
- `docs/verification/b106.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前/改后 `--keys tuan`、`--keys xian` 前 12 条原始输出；
  - `--keys fangan`、`--keys jinan` 改后仍是第 0 条的原始输出；
  - `--keys "tu'an"`、`--keys "xi'an"` 对照；
  - `--retype-audit` 两套语料的 `retype_audit_savable` 行 + `--report-diff` 计数；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 出包文件名。
- `## 4. 结论` 逐条核对上面 4 条验收点，缺一条要写清为什么没做到。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 3 轮，构建最多 3 次。第 1 轮结束前必须有 `docs/verification/b106.md` 骨架 + §2 的改前名次表落地；
第 2 轮结束前要有可复跑的 `图案`/`西安` 名次改善证据；到预算没做到就停，把现状写进 §4。

**第 10 分钟前先建 `docs/verification/b106.md` 骨架**（节标题 + 口径写满），再动 `src/`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
