# 任务：retype 目标缺失 99 条按词库归因分桶，挑可救桶落地（b79，Closes #496）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b76 / b77 把 189 条 retype 判完（`docs/verification/b76.md`、`b77.md` 已合）：`audited=143`，
其中 `savable=41`、`savable_top3=13`，而 **`target_missing=99`** 占了绝大多数——串能解出候选表，
目标文本却不在表里。这是词典 / 生成缺口，排序改动救不了它。本单先把这 99 条按「目标词在哪儿」
归因分桶，再挑最大可救桶落地一处通用召回改动。

## 已核实事实

- 语料只读：`~/.local/share/qingjian/records/input-log.jsonl`（1028710 字节，mtime 2026-12-10 23:13）。
- 基线（b77 合入后 main，本轮以开工时实跑为准，先跑一遍拿 `located0`）：
  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --retype-audit --retype-unlocated | tail -3
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=41 savable_top3=13
  retype_unlocated audited=143 located=41 invalid_keys=3 empty_decode=0 target_missing=99 other=0
  ```
- 明细行格式（制表符分隔）：`retype_unlocated_line\tbucket=<桶>\treason=target_missing\tkeys=<串>`，
  共 99 行；`bucket` 取 `extended` / `typo` / `redo` 三值。
- 判因入口 `tools/replay.cpp:1824` `probeRetype()`（`:1835` `setLearningEnabled(false)`），
  汇总在 `:1913` `runRetypeAudit()`；本单**只读**这两处，不改口径。
- 词典建表 `src/pinyin_core.cpp:380` `buildDictionaries()`（`:1061` 调用），
  宽解 `:1499` `wideDecoded()`，切分组 `:2103` `appendSegmentCandidates()`，
  学习词插入位 `src/session_rank.cpp:752` `learnedInsertPosition()`（`pinyin_core.cpp:1849` 调用）。
- 完整排序指标（b78 任务单实测，本单开工时重跑核对：`--mode full --weights-dir build/m9-weights`）：
  `commits=2832 top1=0.978 top3=0.995 avg_rank=0.132 miss=4`（`miss_parse=1 miss_dict=3`），
  holdout 0.2：`commits=558 top1=0.884 top3=0.943 avg_rank=0.701 miss=3`。
- `VERSION` 开工时以 `origin/main` 为准（b78 合入前是 `0.2.50`）：动 `src/` 就按当时值 +1 第三位。

## 要做

1. 99 条 `target_missing` 归因分桶，一次一条不许合并行，四列：
   `keys` / 目标文本（同串 `--keys` 里能对上的那条 commit 文本） / 归因桶 / 依据。
   归因桶固定三类：
   - `dict_present`：目标词在系统词典里（`libime_pinyin` 词典或 `data/` 词表命中），
     但 `./build/huixin-probe --keys <keys>` 的候选表里没有；依据写「在词典、候选表缺」。
   - `user_only`：目标只在用户学习表（`build/m9-weights/learning/weights.tsv` 或
     `~/.local/share/huixin/learning/` 里有该 `keys → 文本`），系统词典没有。
   - `outside`：两边都没有（词库外 / 新词）；依据写清查过哪几个词表。
2. 挑条目最多且有救的那一桶（优先 `dict_present`），落地**一处**通用改动让它进候选表，
   回归必须走末尾追加通道或已有前置规则，不许按具体键串 / 汉字 / 词特判。
3. 改动前后各跑一次 `--retype-audit --retype-unlocated`，给出 `target_missing` 与 `located`
   的变化，以及新落位条目各自的 `--keys` 名次（谁进前 5、谁只离开 -1）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/replay.cpp` 的输出格式与口径，不改 `tests/`、`.github/`、`build/m9-weights/`。
- 不为具体串、字、词加条件分支；不按 `after` 反查日志或词典凑名次。
- 不许让 full / holdout 任何一项绝对条数倒退（`full_rank==0`、`<=2` 各少 1 条即判否），
  逐行 `worse` 必须为 0；`avg_rank` 不许升高。
- 文档、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `src/` 一处改动 + `VERSION` 第三位 +1。
- `docs/verification/b79.md`，五节齐全，`## 3. 原始输出`（PR 正文自动摘这一节）至少包含：
  - 改动前后 `--retype-audit --retype-unlocated | tail -3` 的两组三行汇总，退出码；
  - 99 行分桶表所在的 §2，以及每桶条数与依据；
  - 新落位条目的 `./build/huixin-probe --keys <keys>` 前后 `名次` 对照（进前 5 的单列）；
  - `... --mode full --weights-dir build/m9-weights` 的 `commits=` / `miss_*` 行；
  - `... --mode full --weights-dir build/m9-weights --holdout 0.2` 的 `commits=` 行；
  - `--report` 两份 tsv 的逐行 `full_rank` 比对（`worse` 条数、位移清单）；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 与
    `./build/huixin-probe --cases tests/correction/cases.tsv` 的汇总行；
  - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 三轮与 `worst_p99`
    （机器忙时与 main 同机成对量，两列并排）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 产物名、`./scripts/check-deb.sh` 汇总行。
- `## 4. 结论` 逐条核对验收点，每项「是 / 否」并指向 §3 的具体行。
- `## 5. 没做到的事` 写清词库外那批为什么救不了（带 grep 与 `--keys` 原始输出）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 14 轮，构建最多 3 次。第 4 轮前必须落下 99 行分桶表；到第 12 轮
`located` 仍 < `located0 + 4` 或任何一项 full / holdout 倒退没修回来，就只交判死文档
（写清卡在哪一桶、哪一行），不要继续试。
