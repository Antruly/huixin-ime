# 任务：retype 可救回前三收口——28 条逐条判因并抬 ≥5 条进前三（b78，Closes #494）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b76 / b77 已经把 189 条 retype 判完（`docs/verification/b76.md`、`b77.md`，PR #490、#493 已合）：
`audited=143 savable=41 savable_top3=13`。剩下 28 条的目标就在候选表里，名次 4–30，
用户看得见却排在第 2 页，于是退格重打。本单把这 28 条逐条判因，落地一处通用排序改动，
至少 5 条抬进前三。

## 已核实事实

- 语料只读：`~/.local/share/qingjian/records/input-log.jsonl`（1028710 字节，mtime 2026-12-10 23:13）。
- 本机基线（2026-12-12 main `7fff945`，`VERSION=0.2.50`，本轮独立构建实跑）：
  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --retype-audit | tail -2
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=41 savable_top3=13
  退出码 0
  ```
- 41 条可救回的 `rank=` 分布：`rank=0` 10、`1` 2、`2` 1、`4` 2、`5` 7、`6` 3、`7` 1、`8` 2、
  `10` 3、`11` 1、`12` 1、`16` 1、`17` 1、`18` 1、`19` 1、`22` 1、`28` 2、`30` 1。
  4–8 名一档 15 条，是主要目标面。
- 28 条明细可直接取：`./build/huixin-replay --log <语料> --retype-audit | grep -P '^retype\t'`
  的 `rank=` 列 >2 的行（每行 8 列：`bucket` / `before` / `after` / `of` / `keys` / `text` / `rank`）。
- `--retype-audit` 的会话是 `setLearningEnabled(false)`（`tools/replay.cpp:1855` 起 `retypeRank()`，
  `:1913` 起 `runRetypeAudit()`，`:1963` 累加 `savableTop3`，`:1993` 打汇总行）。
  学习表垫分的机制在这里不生效，改动必须落在基础排序 / 解码通道。
- 候选与来源可用 `./build/huixin-probe --keys <keys>` 看，每行 `名次<TAB>文本<TAB>correction=<bool><TAB>rule=<规则><TAB>source=<串>`。
  例：`jping` 前三名 `酒瓶 / 橘皮嗯 / 鸡皮嗯`（后两条 `rule=segment`），`简评` 第 5；
  `tiez` 前四名 `帖子 / 提额则 / 提额砸 / 提额`，`贴纸` 第 5。判因表的名次以 `--retype-audit` 为准，
  `--keys` 只用于看通道。
- 排序入口：`src/session_rank.cpp:1053` `SessionRanker::rank()`，`src/session_rank.cpp:1154`
  `learnedInsertPosition()`；解码宽解在 `src/pinyin_core.cpp:1499` `wideDecoded()`，
  合法串判定 `src/pinyin_core.cpp:770` 起。
- 当前 full / holdout（同 main、`build/m9-weights`，本轮实跑）：
  ```text
  commits=2832 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=4
  events=2836 top1_all=0.977 top3_all=0.994 mrr_all=0.985
  miss_parse=1 miss_dict=3 miss_truncated=0
  retype=189 retract=17
  （holdout 0.2）commits=558 top1=0.884 top3=0.943 mrr=0.918 avg_rank=0.701 miss=3
  ```
- `VERSION` 当前 `0.2.50`；本单改 `src/` 则必须同时 `0.2.51`。

## 要做

1. 28 条逐条判因表：每条一行，列 `before` / `keys` / 目标 / 当前名次 / 前三名（文本 + `rule` + `source`）/
   没进前三的直接原因（切成碎词被压、同串高频词占位、通道缺失、评分差距等）。28 行不许少，不许合并行。
2. 按表落地一处通用改动（一个机制或一个常量），至少 5 条从 `rank>2` 抬到 `rank<=2`，
   `savable_top3` 13 → ≥18。改动必须是通用规则（词频 / 通道权重 / 长度或切分惩罚），
   不许出现具体键串、具体汉字、具体词的条件分支。
3. 给出改动前后的 `--retype-audit` 两行汇总，以及逐条名次变化（`before`、`text`、旧名次 → 新名次），
   进前三的条目单独列出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/replay.cpp`（`--retype-audit` 口径与已有输出行一条不动），不改 `tests/`、`data/`、
  `build/m9-weights/`、`.github/`。
- 不改评测命令、门槛与分母口径（`commits` / `events` / `savable` 定义）。
- 不针对具体键值、具体汉字、具体词加特判；不按 `after` 反查词典或日志来「凑」名次。
- 不许只把 5 条抬上去而让 full / holdout 任何一项倒退；`full top3` 少 1 条即判否（2818 是底线）。
- 文档、注释、提交信息里不出现代理 / IDE 工具名，不写关闭关键字以外的无关内容。

## 交付物

- `src/` 一处改动 + `VERSION` `0.2.50` → `0.2.51`。
- `docs/verification/b78.md`，五节齐全，`## 3. 原始输出`（PR 正文自动摘这一节）至少包含：
  - 改动前后 `... --retype-audit | tail -2` 的两行汇总，退出码；
  - 28 条判因表所在的 §2 与逐条名次变化（进前三的 5 条以上逐条列出）；
  - `... --mode full --weights-dir build/m9-weights` 的 `commits=` / `events=` / `miss_*` / `retype=` 行；
  - `... --mode full --weights-dir build/m9-weights --holdout 0.2` 的 `commits=` / `events=` 行；
  - `./build/huixin-probe --cases tests/correction/cases.tsv` 与
    `./build/huixin-session-probe --cases tests/session/cases.tsv` 的汇总行；
  - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 三轮与 `worst_p99` 行
    （忙机需与 main 同机成对量，两列并排）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 产物名、`./scripts/check-deb.sh` 汇总行。
- `## 4. 结论` 按判据逐项核对，每项「是 / 否」并指向 §3 的具体行。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 14 轮，构建最多 3 次。第 4 轮前必须落下 28 行判因表；到第 12 轮 `savable_top3` 仍 <18 或
任何一项 full / holdout 倒退没修回来，就只交判死文档（写清卡在哪一条、哪一行），不要继续试。
