# 任务：rank 2–3 事件逐条判因（task-b64，closes: no）

Refs #183。本单只做取证与文档：不改引擎、不改权重、不改词库、不改测试、不改 `VERSION`。

## 背景

b62 对账（`docs/verification/b62.md`）：`full top3` 2812/2826 已卡在门槛零余量，
`holdout top1` 479/553 差 9 条；b62 §4.3 的结论是「必须把已定位、但排在第 2 名及以后的条目抬到第 1」，
不是召回问题。现在没有逐条依据说明「差一名」的原因：同键高频词占位？全拼与缩写来源不同？
上下文/学习权重被压？被 suppress？没有这张表，抬名次只能按按键做，做不了按机制做。

## 已核实事实

1. `--report` 表头在 `tools/replay.cpp:1065`：`keys pinyin text logged_rank base_rank session_rank full_rank`；
   `--report-detail` 追加 `path source first_text first_correct first_<八项> target_correct target_<八项>
   full_input target_unigram first_unigram first_kind second_text second_kind second_score target_kind
   second_<八项> second_unigram`；末尾固定追加 `events top1_all top3_all mrr_all`。
   **列下标按表头现算，不要写死列号**（带不带 `--report-detail`、full 与非 full 的列数都不同）。
2. `events` 列只对候选通道记 1（`tools/replay.cpp:1128` 起的 `row()` 注释与实现）；
   过滤 `events==1` 后的条数与统计行 `commits` 一致（b62 §2.1）。
3. 八项得分顺序 `base/source/session/global/context/penalty/suppress/score`，见
   `tools/replay.cpp:983` 的 `ScoreDetail` 注释与 `fillScore()`；`first_kind/target_kind` 单字符：
   `F` 全拼 / `A` 缩写 / `C` 纠错 / `S` 整句（`tools/replay.cpp:1008` 的 `kindOf()`）。
   名次 `rank` 从 0 起，`rank==0` 是第 1 名，所以本单要的是 `rank` 为 `1` 或 `2` 的行（第 2、3 名）。
4. b62 现有条数（同为 `82806a2` 基线）：full `commits=2826 top1=0.973(2751) top3=0.995(2812)`，
   第 2–3 名共 61 条；holdout `commits=553 top1=0.866(479) top3=0.935(517)`，第 2–3 名共 38 条。
   两组数必须复现；对不上先查列口径，不要先分类。
5. `--weights-dir` 指主工作区的 `build/m9-weights`（该目录 gitignore，只在主工作区有）；
   `--holdout 0.2` 自己从学习侧日志重算权重，空目录也能复现，会打印 `rebuilt_weights=`。

## 要做

1. 构建并跑两条报表：

```bash
./scripts/build.sh
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --report /tmp/b64-full.tsv --report-detail
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --holdout 0.2 \
    --report /tmp/b64-hold.tsv --report-detail
```

2. §2 口径：先写清从表头取到的列名与下标，以及 `penalty`/`suppress` 在本基线报表里的符号
   （负分还是正分，照实写，不要猜）。然后 `awk -F'\t'` 取 `events==1` 且 `full_rank` 为 1 或 2 的行，
   分别数 full 与 holdout，数字必须等于 61 / 38。

3. §3 逐条表：一条一行，字段按此顺序固定：
   `keys | text | rank | target_kind | first_text | first_kind | score差 | 主导分项 | 分类`
   - `score差` 写 `first_score - target_score`，保留三位小数；
   - 「主导分项」= 两侧八项里 `|first_i - target_i|` 最大且不为 0 的那一项的名字；全为 0 写 `-`；
   - 分类互斥，判定顺序固定：`suppress`（`suppress` 差是主导项）→ `learn`（主导项是 `session` 或 `global`）
     → `context` → `base`（主导项是 `base`、`source` 或两侧 `unigram` 差）→ `other`；
   - 两组分开列表，每组表末给四类条数与占比；四类加总必须等于 61 / 38。

4. §4「最小可修清单」：只列能覆盖 ≥3 条的**机制**（不是逐键），每条写：
   机制一句话、覆盖条数（full / holdout 各几）、预期抬到第 1 的条数、会不会把现在 top3 内的条目挤出去
   （full top3 已是零余量）、要动的位置（`文件:函数`，只写位置，不改代码）。
   没有 ≥3 条的机制就写「无可归并机制」，并给出最多能补几条。

5. §4 末一句话回答：`#183` 差的 9 条能不能靠抬名次补上、要补上得先做哪一条机制。

## 不许

- 只许改 `docs/verification/b64.md`；不改 `src/`、`data/`、`tests/`、`VERSION`、`docs/PLAN.md`、`.cc/`。
- 不改引擎、不调权重、不动词库、不新增 `tests/` 行；不按 holdout 调参（holdout 只做交叉核对，
  列出的机制必须对 full 同样成立）。
- 不写死键值，不在代码里按目标文本分支（本单不写代码）。
- 不写仓库外一次性脚本；数字只来自 `./build/huixin-*` 与一行 `awk` 现算。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物 `docs/verification/b64.md`

`## 3. 原始输出` 逐条贴原文，不手抄、不省略：

- `./scripts/build.sh` 末尾 8 行；
- 两条 replay 的 `holdout_from=` / `commits=` / `events=` 行；
- 两条计数 `awk` 的命令与输出（必须打出 61 / 38）；
- 分类计数的 `awk` 命令与输出（四类加总 = 61 / 38）；
- 逐条表全文（99 行，不抽样）。

## 预算

最多 4 轮。不写代码，不需要 main 侧对照构建。第 2 轮前条数必须对上 61 / 38，
第 3 轮前逐条表写完。到预算没做到就停，把已有实测写进文档，不硬撑。
