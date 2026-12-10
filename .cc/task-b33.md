# 任务：会话证据换位——净增 top1 6 条，零回退（b33，Closes #303）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b32 把「2727 条 commits 里净增 11 条」按机制拆开算过一遍：纠正通道 −10、整句让位 −5，
唯一净正的是**会话证据**——第二条有会话加成、第一条没有、分差 < 0.05 的那 6 条，
翻上来零损失（`docs/verification/b32.md` §2）。这单只做这 6 条，不碰别的机制。

## 已核实事实

- `origin/main` = `8bcb512`，`VERSION` = `0.2.14`。
- `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full`
  （本机 main 构建，已复核）：`commits=2727 top1=0.796 top3=0.950 mrr=0.875 avg_rank=0.498 miss=104`；
  `miss_parse=74 miss_dict=30 miss_truncated=0`。
- 同日志 `--mode base`：`commits=2727 top1=0.772 top3=0.948 mrr=0.861 avg_rank=0.530 miss=104`。
- 同日志 `--mode full --holdout 0.2`：`holdout_from=2026-12-07T02:06:03+08:00 learning_commits=2349 holdout_commits=587`，
  `commits=545 top1=0.883 top3=0.963 mrr=0.925 avg_rank=0.323 miss=15`。
- 探针现状（main）：`punct 75/75`、`key 22/22`、`smartpunct 93/93`、`paging 8/8`、`assemble 6/6`、
  `session 35/35`、`config 15/15`、`jianpin 8/8`、`check-deb 31/31`。
- `tools/replay.cpp` 已有 `--report <tsv>`（第 7 列名次）与 `--report-detail`（逐条打印
  `base/source/session/global/context/penalty/suppress/score` 与目标候选逐项分），b32 加的，
  直接可用，不必重写。
- b32 §1.5 列出的 6 条会话证据事件（keys、正确条）：`zg`/这个、`xueyuan`/学员、`pin`/拼（2 条事件）、
  `qm`/前面、`hm`/后面；分差 0.028835–0.045851，全部名次 1，目标 `session` 0.006914–0.035475。
- 打分落点在 `src/huixin.cpp` 组候选处与 `src/session_rank.cpp` 的会话加分（b32 §1.1 口径）。
  动它们之前先读 `~/.local/opt/huixin-deps/usr/include/LibIME`、`.../Fcitx5/Core` 的头文件确认接口。

## 要做

1. **先出对照表，不许先改代码**：`--report a.tsv`（main 构建）与 `--report b.tsv`（分支构建）
   各跑一次，`--report-detail` 只用来核对分差。写 `docs/verification/b33.md` 的 `## 1. 分层清单`：
   按「第一条 session 是否为 0」× 「分差 < 0.05 / ≥ 0.05」两组四格，给条数与命中数。
2. **只改一处**：候选排序定稿时，若 `cand[0]` 的会话项为 0、`cand[1]` 的会话项 > 0，
   且 `score[0] - score[1] < 0.05`（严格小于，浮点留 1e-9 余量），交换前两位。
   只动前两位，不动分数、不改会话加成本身、不加全局常数。代码里用中文短句注释写清
   「为什么只可能影响这一格」。
3. **逐事件证据**：贴 `--report` 两侧 diff，逐条 `keys<TAB>text<TAB>a_rank→b_rank`。
   硬条件：**main 上名次 ≤2 的事件掉到 ≥4 的条数必须为 0**；净增 top1 ≥ 6 条；
   `holdout top1` 不低于 0.883。
4. `VERSION` 第三位 +1：`0.2.14` → `0.2.15`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/punctuation.*`、`src/huixin.cpp` 的标点分支、学习链路写入侧（`global_learner.*`、
  `session_rank` 的写入侧）、探针语义；不加召回、不改 `miss` 口径。
- 不用全局权重常数凑数（`kContextWeight` 一类），不许为了这 6 条去动纠正通道或整句让位。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- 一处代码改动（会话证据换位）。
- `docs/verification/b33.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - main 与分支 `--report` 的统计行与 diff 清单；
  - 八项探针与 `check-deb` 的 `total=` 末行；
  - `--mode full`、`--mode full --holdout 0.2` 的 `commits= top1=` 行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对：净增 top1 条数、掉出 ≤2 的条数、holdout 数值。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 160 轮，构建最多 6 次。第 80 轮之前 `## 1. 分层清单` 必须已落地；否则停止改代码，
只交清单与判死结论（照 b32 的写法：逐机制算上限，别硬撑）。
