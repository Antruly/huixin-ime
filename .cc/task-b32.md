# 任务：排序切片——真实语料 top1 0.796 → 0.800（b32，Closes #297）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#53` 的 0.85 离现在太远（full `top1=0.796`），一单吃不下。这单只取一个分母能算清的切片：
2727 条 commits 里净增 11 条 top1 就是 0.800。要求是**只动一个桶、逐事件有证据**，
不许用全局权重常数去撞数（b17 第 3 轮就是这么被打了三次回）。

## 已核实事实

- `huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base`（0.2.13，`origin/main` = 6c5fecc）：
  `commits=2727 top1=0.772 top3=0.948 mrr=0.861 avg_rank=0.530 miss=104`，`miss_parse=74 miss_dict=30 miss_truncated=0`
- 同日志 `--mode full`：`commits=2727 top1=0.796 top3=0.950 mrr=0.875 avg_rank=0.498 miss=104`
- 同日志 `--mode full --holdout 0.2`：`commits=545 top1=0.883 top3=0.963 mrr=0.925 avg_rank=0.323 miss=15`
- `--report <file>` 每行一条事件，第 7 列是名次（`skill`/`docs` 里已用过这个口径：`rank==0` 记 top1、`rank<=2` 记 top3、`rank<0` 定位不到）。
- 探针现状（`origin/main` 本机构建）：`key 22/22`、`punct 75/75`、`smartpunct 93/93`、`paging 8/8`、`session 35/35`、`config 15/15`、`assemble 6/6`、`check-deb 30/30`。
- 打分入口在 `src/huixin.cpp` 组候选处、`src/session_rank.cpp` 的会话加分、`src/pinyin_core.cpp` 的 `keysMatchPinyin` 口径；上下文加分只给「每个音节至少吃一键、键正好分完」的候选（b17 的结论，别再改这条）。

## 要做

1. **先出分层清单，不许先改代码**：用 `--report a.tsv`（`origin/main` 构建）与 `--report b.tsv`（分支构建）各跑一次，
   写 `docs/verification/b32.md` 的 `## 1. 分层清单`：按 keys 长度（1–2 / 3–4 / ≥5）、简拼 vs 全拼、
   main 名次（0 / 1 / 2 / ≥3）、首条字数 vs 正确条字数分桶，给出各桶条数与命中数。
2. **只挑一个桶**做定点改动，条件写死：桶内 main 名次只允许 0–2，且首条与正确候选的分差
   `< 0.05`（打印分差，不许凭感觉）。改动只允许发生在该桶命中的打分路径上，
   并在代码里写清为什么只影响这一桶（注释用中文，短句）。
3. **逐事件证据**：贴 `main` 名次 ≤2 的事件在本分支的名次变化清单。
   硬条件：**main 上名次 ≤2 的事件，掉到 ≥4 的条数必须为 0**；净增 top1 ≥ 11 条。
4. `VERSION` 只动第三位：`0.2.13` → `0.2.14`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/punctuation.*`、`src/huixin.cpp` 的标点分支、学习链路（`global_learner.*`、`session_rank` 的写入侧）、`tools/` 以外的探针语义。
- 不新增召回、不改 `miss` 口径、不改 `test`/`docs` 里已有的验收数字。
- 不用全局常数改值（`kContextWeight` 一类）；不引入 `/tmp` 一次性脚本做分析，分析只用 `--report` 的 tsv 和仓库里的探针。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- 代码改动（一个桶）。
- `docs/verification/b32.md`，必须有 `## 3. 原始输出`：
  - `main` 与分支两侧 `--report` 的统计行（各桶条数/命中数）；
  - 名次变化清单（只列变了的，逐条 `keys<TAB>text<TAB>a_rank→b_rank`）；
  - 七项探针与 `check-deb` 的 `total=` 末行；
  - `--mode full`、`--mode full --holdout 0.2` 的 `commits= top1=` 行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对：净增 top1 条数、掉出 ≤2 的条数、holdout 数值。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 200 轮，构建最多 6 次。第 100 轮之前 `## 1. 分层清单` 必须已落地（只有一个桶的清单也算落地）；
否则停止改代码，只交清单与判死结论。
