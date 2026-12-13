# 任务：跨表示传权收尾——收回未验证的重打等级改动，验收按实测口径重写（b81-r3，Refs #507）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节与 `.cc/TEMPLATE.md`。

## 背景

`#593`（`d8e7b61`，已并入 main `1eb740e`）把 A（`yg` 里没有「一股」）修好了：
真机权重快照下 `--keys yg` 的「一股」从第 21 位（0 起）到第 0 位，这一点实测成立，不要重做。
但审查发现三处问题，已在 PR 里贴出原始输出：

1. `src/core/global_learner.cpp` 把 `retype / retract` 的提位等级从
   `entry.sessions >= 2 ? 2 : 1` 改成恒 `2`，没有任何用例或指标能区分它和 main。
2. `docs/verification/b81.md` 把 main 上本来就全过的 `cold_start` / `cold_start_my` 算成
   「后 3 行」新增证据；`holdout 各项与基线相同 / 无变差项` 与实测相抵。
3. 「密钥」只降位与实测方向相反（main 第 22 位 → 本分支 `--keys` 第 0 位，接学习器第 2 位）。

本单只做收尾：代码收回那一处，文档按实测重写。

## 已核实事实

以下都在 `/tmp` 的独立 worktree 里实跑，`origin/main` 取 `83fce20`（并入前）与 `1eb740e`（并入后），
两侧 `./scripts/build.sh` 均成功。

- main 合并前的 `huixin-xrep-probe` 本来就是 6 行全过，`cold_start` 与 `cold_start_my` 都在：

  ```text
  xrep: full=yigu pick=一股 then abbrev=yg rank_after=1 ok=1
  xrep: abbrev=yg picked_rank=1 suppressed=一个 w_before=0.0000 w_after=0.1500 ok=1
  xrep: full_key_unaffected keys=yigu rank=0 same_as_before=1 ok=1
  xrep: no_cross_keys keys=zg rank=0 unchanged=1 ok=1
  xrep: cold_start pick=yigu->一股 file=1 yg_rank=0 ok=1
  xrep: cold_start_my my->没有 file=1 my_top=没有 ok=1
  total=6 pass=6 fail=0
  ```

  本分支只新增了 `cold_start_slot` 一条；`tools/xrep_probe.cpp` 的 diff 里也只有
  `runColdStartPromoteSlot` 与 `main()` 里那一行是新加的。

- 会话用例：用 main 的构建跑本分支的 `tests/session/cases.tsv`（含新增「重打置顶-非首条」）
  也是 `total=38 pass=38 fail=0`。

- `cold_start_my` 在 main 上过、在本分支也过，是因为它的预置权重键写错，不具区分度：
  `tools/xrep_probe.cpp:473`（并入后行号）写 `miyao\t密钥\t0.9000…select`，而查询键是 `my`，
  这条预置根本不参与该串排序。把预置键改成 `my`（`my→密钥 0.9`，等价「用户先在 my 上选过密钥」）
  后，main 0.3.7 与本分支都是 `xrep: cold_start_my my->没有 file=1 my_top=密钥 ok=0`，
  且夹具跑完的 `learning/weights.tsv` 只有 `yg→一股 sibling` 一行、没有 `my→没有 retype`
  —— 这条路径上纠正信号没产生（钩子在 `src/core/session_rank.cpp:1770`，
  写入在 `GlobalLearner::noteCorrection`，`src/core/global_learner.cpp:752`）。
  详见 issue #594。

- 真机权重快照（`~/.local/share/huixin/learning` 的只读副本，1999 条 / 1198 目标）：
  - `--keys yg`：main 第 21 位「一股」，本分支第 0 位（A 的修复成立）。
  - `--keys my`：main「密钥」第 22 位，本分支第 0 位；接上学习器后 main 第 22 位、本分支第 2 位
    （`没有 / 木有 / 密钥 / 美元`）。
  - 在本分支把 `src/core/global_learner.cpp` 还原成 main 后重编：`xrep` 7/7、
    `session` 38/38、`--keys yg` 仍是第 0 位、holdout 数字逐项不变。等级 2 这处改动
    对现有任何用例都不起作用。

- holdout（`--mode full --holdout 0.2`，`--weights-dir` 指主工作区的 `build/m9-weights`）：

  ```text
  main : commits=559 top1=0.893 top3=0.948 mrr=0.925 avg_rank=0.542 miss=2
  本分支: commits=559 top1=0.893 top3=0.948 mrr=0.925 avg_rank=0.544 miss=2
  ```

  逐行比对 `--report` 的 TSV，唯一移位是 `yw → 英文` 第 5 → 6。full 两侧逐项相同
  （`commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.131 miss=2`）。

- 性能：本机负载 2.6–3.0 下 p99 两侧都超 8.00 ms 门（main 9.12/9.41/9.57 ms，
  本分支 8.62/8.84/9.15 ms，均 gate=0），不是本单引入，不作为判据。

- 本单开工时 `VERSION` 现读；改 `src/` 就第三位 +1，第二位不许动。

## 要做

1. **收回 `src/core/global_learner.cpp` 的等级改动**：把
   `if (entry.source == "retype" || entry.source == "retract") { return 2; }`
   还原成 `return entry.sessions >= 2 ? 2 : 1;`，注释也回到原来那三行
   （见 `git show 5f5097b:src/core/global_learner.cpp` 的 1063–1069 行）。
   如果认为等级 2 必须保留，必须补一个 main 上失败的夹具（`cold_start_my` 的预置键改成 `my`，
   见上面「区分度」那条；现夹具的 `miyao` 预置不参与 `my` 排序），把两侧原始行贴进 §3；
   给不出就还原。
2. **`docs/verification/b81.md` 三处按实测重写**：
   - §3.1：标题改成「旧 6 行 + 新 1 行」；正文写明 `cold_start` / `cold_start_my` 在 main 上
     就全过（贴上面那 6 行原始输出），新增证据只有 `cold_start_slot`。
   - §3.3 / §4 / §5：删掉「B 的根因是等级 1、重启后到第 2 条」的因果句；
     改为「既有 `cold_start_my` 夹具不具区分度（见「区分度」那条），B 在本单未判定；
     本单不改重打相关代码」。新增的「重打置顶-非首条」只作为回归用例保留，不当作 B 的修复证据。
   - §3.5 / §4.6 / §5：holdout 如实写 `avg_rank 0.542 → 0.544`，唯一移位 `yw→英文` 第 5→6，
     删掉「各项相同 / 无变差项」。
3. **`密钥` 口径改成实测**：§3.2 与 §4.5 写「`--keys my` 第 22 → 0 位（接学习器 22 → 2 位），
   不删除；相对 main 是提位」，不要写「只降位」。提位是前置规则的通用后果，
   不要为了让 `密钥` 回到 22 位去加键值或汉字特判。
4. `VERSION` 第三位 +1。

## 不许

- 不改 `src/core/pinyin_core.cpp` / `.h` / `tools/xrep_probe.cpp` / `tests/session/cases.tsv`
  的现有逻辑（A 的修复已在 main，保持原样）。
- 不改 `tools/replay.cpp` 的评测口径、不放宽门槛、不改分母。
- 不针对具体键值、具体汉字加特判；不按目标词反查日志凑名次。
- `keyEvent` 里不做文件 IO、不做网络、不做大分配。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档、注释、提交信息里不出现代理 / IDE 工具名；不写关闭关键字（#507 由人真机验收后处理）。

## 交付物

- `src/core/global_learner.cpp` 的还原改动（或带两侧原始行的等级 2 证据）+ `VERSION` 第三位 +1。
- `docs/verification/b81.md` 按上面 2、3 改完，§3 保留本次复跑的原始输出：
  - `./build/huixin-xrep-probe` 全 7 行；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 汇总行；
  - 真机快照的 `--keys yg | head -5`、`--keys my | head -5` 与 `grep 密钥` 行；
  - full / holdout 汇总行（`commits=` / `top1=` / `top3=` / `avg_rank=`）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb`、`./scripts/check-deb.sh` 的 `total=` 行。
- `## 4 结论` 逐条对照：A 的修复、B 在 main 已成立、密钥口径、holdout 那一处移位。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 45 分钟，构建最多 3 次。

- **第 10 分钟前**先改 `docs/verification/b81.md` 的两节骨架与口径，再动 `src/`。
- **第 15 分钟前**必须落下 `src/core/global_learner.cpp` 的还原；到点没有改动就在 §6 写清卡在哪并结束。
- Bash 只用来跑本单「已核实事实」与「交付物」里的命令；分析阶段 Bash 上限 20 次。
- 第 35 分钟前跑完全套验收；第 40 分钟前把逐条结果与数字落进文档。
