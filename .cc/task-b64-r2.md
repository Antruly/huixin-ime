# 任务：rank 2–3 事件逐条判因（task-b64-r2，closes: no）

Refs #183。本单只做取证与文档：不改引擎、不改权重、不改词库、不改测试、不改 `VERSION`。

## 背景

第 1 轮（`.cc/logs/cc-task-b64.md-1211232846.log`）报表与两条计数都已跑出来，但预算耗在
「为什么部分行 `target_*` 全为空」的源码考古上，`docs/verification/b64.md` 一直没落盘，
按「代理未产出改动」出队。本轮把那部分结论直接写进任务单，并强制**边算边写文件**。

## 已核实事实

下列各条已核对过，照用，不必再翻一遍。

1. 明细为空是**报表侧限制**，不是数据缺失：`tools/replay.cpp` 只在
   `scores.size() == cands.size() && !scores.empty()` 时填 `first_*`/`target_*` 那一段
   （现 main 在 2073 行附近，行号现查）；`src/pinyin_core.cpp` 里 rerank 之后仍有
   `cache_.push_back(...)`（1522 / 1747 / 1798 等）不补 `ranked_`，两边长度对不上，
   整行明细就被跳过。这类行：`score差` 与「主导分项」写 `-`，分类记 `other`，
   在 §2 用一句话说明即可。上一轮实测这类行 full 10 条、holdout 4 条。
2. 计数已对上：full 第 2–3 名共 61 条、holdout 共 38 条（`events==1` 且 `full_rank` 为 1 或 2）。
3. 表头现值：`keys pinyin text logged_rank base_rank session_rank full_rank`
   （`tools/replay.cpp:1328`），`--report-detail` 追加列从 1346 行起。
   **任务单里旧的 1065 / 1128 行号已过期，一律按 origin/main 现值现查。**
4. 名次从 0 起：`rank==1` 是第 2 名，`rank==2` 是第 3 名。
5. `--weights-dir` 指主工作区的 `build/m9-weights`（gitignore，只在主工作区有）；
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

2. **先落盘**：报表一出来就在 `docs/verification/b64.md` 写 §1 口径（列名与下标、`penalty`/`suppress`
   在本基线里的符号，照实写）、§2 空明细说明、两个计数（61 / 38），再往下做 §3。
   每算完 20 行就追加进文档并保存，不许攒到最后一次性写。
3. §3 逐条表，一条一行，字段顺序固定：
   `keys | text | rank | target_kind | first_text | first_kind | score差 | 主导分项 | 分类`
   - `score差` = `first_score - target_score`，三位小数；明细为空的行写 `-`；
   - 「主导分项」= 两侧八项里 `|first_i - target_i|` 最大且不为 0 的那项名字；全 0 或明细为空写 `-`；
   - 分类互斥，判定顺序固定：`suppress` → `learn`（主导项是 `session` 或 `global`）→ `context`
     → `base`（主导项是 `base`、`source` 或两侧 `unigram` 差）→ `other`；
   - full 与 holdout 分开列表，每组表末给四类条数与占比，四类加总必须等于 61 / 38。
4. §4「最小可修清单」：只列能覆盖 ≥3 条的**机制**（不是逐键），每条写：机制一句话、覆盖条数
   （full / holdout 各几）、预期抬到第 1 的条数、会不会把现在 top3 内的条目挤出去
   （full top3 已是零余量）、要动的位置（`文件:函数`，只写位置，不改代码）。
   没有 ≥3 条的机制就写「无可归并机制」，并给出最多能补几条。
5. §4 末一句话回答：`#183` 差的 9 条能不能靠抬名次补上、要补上得先做哪一条机制。

## 不许

- 只许改 `docs/verification/b64.md`；不改 `src/`、`data/`、`tests/`、`VERSION`、`docs/PLAN.md`、`.cc/`。
- 不再读源码查空明细的根因（第 1 条已给结论）；不复算已给的 61 / 38，
  除非自己算出来对不上——那时才按表头口径核一遍。
- 不写代码，不改引擎、不调权重、不动词库、不新增 `tests/` 行；不按 holdout 调参
  （列出的机制必须对 full 同样成立）。
- 不写死键值，不按目标文本分支。
- 不写仓库外一次性脚本；数字只来自 `./build/huixin-*` 与一行 `awk`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

`docs/verification/b64.md`，`## 3. 原始输出` 逐条贴原文，不手抄、不省略：

- `./scripts/build.sh` 末尾 8 行；
- 两条 replay 的 `holdout_from=` / `commits=` / `events=` 行；
- 两条计数 `awk` 的命令与输出（必须打出 61 / 38）；
- 分类计数的 `awk` 命令与输出（四类加总 = 61 / 38）；
- 逐条表全文（99 行，不抽样）。

`## 4. 结论` 逐条回答本单第 4、5 条。

## 预算

最多 3 轮，构建最多 2 次。第 1 轮末必须已有文档骨架 + 两个计数落盘；第 2 轮末 §3 表至少 60 行。
到预算没做完就停，把已有实测写进文档，不硬撑。
