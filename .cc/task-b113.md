# 任务：补一份 savable_top3=53 的复核证据并关闭 #675（b113，Closes #675）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#675` 的目标是「retype 审计 `savable_top3` 49 → ≥53」。b109（PR #680）先抬到 51，
b110-r2（PR #688）再把 `lje→连接` 从第 9 名提到第 2 名，冻结根上实测已是 53。
本单只做一件事：**在冻结根上重跑审计，把原始输出落成关闭证据**。不改实现。

## 已核实事实

- `origin/main = 703c175`（`VERSION` 0.3.28，开工先 `cat VERSION` 现读）。
- 冻结数据根已固化到仓库外目录 `$R = /home/zwy/.local/share/huixin-frozen/b110`，
  `/tmp` 下的同名副本会被清掉，用这个路径。开工前先核 sha256：

```text
4029eeb513c371914273380db5308009462502530927e3740f23f51cee3321c6  $R/huixin/learning/ngram.tsv
98eeffd172214aa510e62878f1507d6b3746b3881e18c76f410f7f7101ceaa88  $R/huixin/learning/weights.tsv
```

- 2026-12-14 在 `703c175` 的 detached worktree 上实测（`XDG_DATA_HOME` 与 `--weights-dir` 同指 `$R`）：

```text
retype_audit_savable audited=143 savable=65 savable_top3=53
```

- 其中 `rank ≤2` 的条目里包含：`ljie→连接 rank=2`、`gundong→滚动 rank=2`、
  `youxianji→优先级 rank=2`、`jiance→检测 rank=2`；仍在 4 名以后的是
  `zhineng→智能 rank=5`（`zieng` 那条；`zineng` 那条已是 2）、`bianji→编辑 rank=8`、
  `kaifa→开发 rank=8`。
- 审计命令（`$R` 是冻结根，日志用现网那份）：

```bash
XDG_DATA_HOME=$R ./build/huixin-replay \
    --log ~/.local/share/qingjian/records/input-log.jsonl \
    --retype-audit --weights-dir $R
```

- 判定线：`savable_top3 >= 53` 即达 `#675` 目标。审计每条单独建会话、
  `setLearningEnabled(false)`，不受现网学习数据影响。

## 要做

1. **第 10 分钟前**建 `docs/verification/b113.md` 骨架（七节标题 + 口径写满），再跑命令。
2. 在 detached worktree（`git worktree add -q --detach $W origin/main`）里
   `./scripts/build.sh`，二进制只用这棵树编出来的；主工作区 `build/` 可能残留别的分支产物。
3. 核 `$R` 两个文件的 sha256 与上面逐字相同，把 `sha256sum` 原始输出贴进文档。
4. 跑审计命令，原文贴 `retype_audit_savable` 行；把 7 条目标（`ljie`/`gundong`/`youxianji`/
   `zhineng`(两条)/`bianji`/`kaifa`）的 `retype` 行逐条贴出，做成「目标词 / 本次 rank / 是否 ≤2」表。
5. 跑同机 `--keys` 抽查 `ljie`、`zhineng`、`jiance`（空 `XDG_DATA_HOME`）贴前 3 行，作为旁证。
6. 结论一节写清：`savable_top3` 实测值是否 ≥53；三条仍在 4 名以后的目标各自原因（不要求本轮修）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`VERSION`：本单只补证据，实现在 `#688` 已在 main。
- 不改成审计口径（`audited`/`savable` 的算法一行都不许动）。
- 不用仓库外一次性脚本分析日志；只用 `build/huixin-replay` 与 `awk`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `docs/verification/b113.md`，必须有：
  - `## 1. 口径`：冻结根路径、两个 sha256、日志路径、`rank ≤2` 定义；
  - `## 3. 原始输出`：`sha256sum`、`./scripts/build.sh` 末尾 8 行、
    `retype_audit_savable` 行、7 条 `retype` 行、`--keys` 抽查输出；
  - `## 4. 结论`：逐条对 `#675` 的目标（≥53）与「rank ≤3 的 49 条一条不掉」给结论；
  - `## 5.` 写明是否可关闭 `#675`，以及三条深位目标留给谁（`#496` 的后续桶）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 8 轮，构建最多 2 次。**第 3 次 Bash 之前必须写出 `docs/verification/b113.md` 骨架**，
第 8 次之前必须跑完审计、把原始行填进文档。整轮不许只读代码不出数字：本单没有任何
`src/` 改动要读，命令跑完即可收尾。
