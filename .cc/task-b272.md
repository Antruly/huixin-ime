# 任务：b272——三层学习权重（贪心 > 应用 > 全局）+ 边际递减 + Delete 分层降权（task-b272，Closes #1201）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

用户要求：除全局学习外加应用级学习（不同应用各一套），优先级 上下文贪心 > 应用 > 全局；步长也按这三级递减；学得越多单次增量越小（全局最慢、后面只微调），连续多次才多加、偶发一次少加；Delete 同时降应用与全局权重，应用层首次最重、连续递减，全局只做固定微调不受连击影响。

## 已核实事实

- 当前只有一层全局学习表：`LearnConfig`（`src/core/global_learner.h:23-41`）默认 `etaSelect=0.004`、`wMax=1.0`、`halfLifeDays=30`、`maxTargetsPerPattern=8`、`maxEntries=2000`；无 app 维度。`recordSelectionLocked()`（`src/core/global_learner.cpp:613-668`）增量 `etaSelect/sqrt(picks)`，同会话同对只计一次。
- 落盘格式 `serializeEntry()`（`src/core/global_learner.cpp:1516-1533`）：`pattern target w nEff sessions first last source`，文件 `<dir>/learning/weights.tsv`；撤销栈 `undo.tsv`。
- 应用名已可得：`Engine::logCommit()` 写 `commit.app = inputContext->program()`（`src/fcitx5/huixin.cpp:752`）；`keyEvent` 里 `program = inputContext->program()`，换应用/空闲 5 分钟重开会话，并 `session->noteApp(program)`（`huixin.cpp:1155-1179`）；`SessionTracker::setApp()`（`src/core/session_rank.cpp:1455-1465`）目前只重置会话。
- 现有打分：`SessionRanker::rank()`（`src/core/session_rank.cpp:1192-1197`）`base + 0.20*source + 0.60*session - 0.50*penalty + 0.50*global + 1.70*context - 0.35*suppress`；常量 `kGlobalWeight=0.50`（`session_rank.h:363`）、`kContextWeight=1.70`（`:377`）、`kContextChainWeight=0.6`（`:381`）、`kSourceWeight/kSessionWeight/kPenaltyWeight`（`session_rank.cpp:21-23`）；提位 `promotionLevel` 在 `session_rank.cpp:1242-1262`，`●` 只来自 `retop`/上下文。
- Delete：引擎钩子 `learner_->unlearn()`（`huixin.cpp:1280`）与会话 `session->unlearn()`（`huixin.cpp:1540`）；`GlobalLearner::unlearn()` 目前是清零正向权重并写 `source=suppress` 抑制（权重 0.30、半衰期衰减）；`tools/unlearn_probe.cpp` 断言这一旧口径（`hadWeight && !afterRecord && suppressed && levelAfter==0` 等）。
- 探针与基线：`./build/huixin-unlearn-probe` 输出 `unlearn: … ok=1` 与末行 `total=… pass=… fail=…`；`./build/huixin-learn-probe --scenario frequency --dir build` 4/4；`huixin-learn-report --dir <dir> --tsv` 列 `pattern target w nEff sessions source first last`；回放基线 `./build/huixin-replay --log tests/replay/full.jsonl --mode full --weights-dir tests/replay/full-weights` → `commits=29 top1=0.897 top3=1.000 avg_rank=0.138 miss=1`，`--mode session` → `top1=0.241 avg_rank=1.207`。
- 仓库没有 `docs/learning.md`，学习参数散在头文件/default 里，本单要补一份设计文档。

## 要做

1. **三层作用域**：`Context`（现有上下文贪心/重打置顶，保持 `●`，最高优先）、`App`（按 `inputContext->program()` 分桶存储，中等速率）、`Global`（现有全局层，最慢）。给 `GlobalLearner`/会话钩子加 scope 维度并传 app 名；App 桶独立落盘（例如 `learning/app-weights.tsv` 或兼容扩展），重启进程读回；旧的 `weights.tsv` 必须照常读入、不丢旧数据。`huixin-learn-report` 能按作用域列出（加 `--scope global|app|all` 与 `--app <名字>`，默认行为不变）。
2. **系数与打分分层**：`step_ctx > step_app > step_global`、`w_ctx > w_app > w_global`；最终得分在现有公式上把 App 项插在上下文与全局之间（App 与 Global 只调排序，不设 `retop`、不带 `●`；上下文命中仍置顶带 `●`）。新增系数写进 `LearnConfig` 并给默认值，全部列进 `docs/learning.md`。
3. **边际递减**：每个 (scope, pattern, target) 累计 `n`（`nEff` 已有），第 n+1 次增量 `= step_scope / (1 + n / K_scope)`（或等价几何衰减，写清公式）；`K_ctx > K_app > K_global`，上限封顶 `wMax_scope`。同一词连续学：第 5 次增量 < 第 1 次；累计 10 次后单次增量 < 首次的 1/4（要贴数字）。
4. **连续选择放大、偶发一次少加**：同一词短窗口（默认 300 秒）内连续选 k 次，增量乘 `min(k,3)/3` 系数（或等价）；孤立一次只给小增量但**不能为 0**，且与 b271「选一次进前 2」兼容（b271 已合入的断言不得回退）。
5. **Delete 分层降权**：候选上 Delete 同时与会话撤销一起作用于 App 与 Global：
   - App 层：首次扣最多，连续按 `stepDel_app`、`/2`、`/3`…（或几何，写进文档）递减；
   - Global 层：固定微调常数 `del_global`，不受连击次数影响，也不套用首次最重规则；
   - `del_app > del_global` 至少一个量级；两层都有地板/封顶，一击不清零；
   - 旧 `unlearn_probe` 的断言按新口径更新，输出里贴 App/Global 权重前后值与三次 Delete 的扣减值，保持 probe 全绿。
6. **探针报表**：扩展 `tools/learn_probe.cpp`（或新增子场景）打印：三层 step/K/weight 系数、某词三层 `n / weight / step`、同词学 1 次 vs 连续 5 次权重与增量、学 10 次后增量、单次 vs 连续 3 次 Delete 的 App/Global 扣减、三层优先级的候选名次与标记（Context 带 `1●`，App/Global 不带）、重开进程读回。`tools/learn_report_probe.cpp` 同步覆盖按作用域/应用过滤。
7. **文档与回归**：新增 `docs/learning.md` 写清三层模型、全部常数/公式/落盘格式/兼容性；`VERSION` 第三位 +1；回放 `full`/`session` top1 下降不超过 0.002、miss 不增加；`./scripts/build.sh`、`--deb` + `check-deb.sh`、`check-cli-selftest.sh`、`huixin-learn-probe`、`huixin-unlearn-probe`、`huixin-learn-report-probe` 全过。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/probe.cpp`、`tools/replay.cpp`、面板/打包脚本；不改与本单无关的词库/纠错/金额通道。
- 不破坏旧 `weights.tsv` 读取与 `huixin-learn-report` 默认输出；不取消半衰期衰减、同会话同对只计一次、退格作废、密码框不记录（B16）等已有保护。
- 不把 App/Global 权重做成置顶 `●`；不让 Delete 一击清零。
- 不碰真机桌面、`~/.config/fcitx5/`；不碰 `fcitx5` / `dpkg` / `apt` / `systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查），临时路径脱敏成 `<tmp>`。

## 交付物

- 三层作用域实现（源码、头文件、配置默认值）、新/改探针、`huixin-learn-report` 作用域过滤、`docs/learning.md`、`VERSION` 第三位 +1。
- `docs/verification/b272.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat` 与 `cat VERSION`；
  - 三层系数原始行：`step_ctx > step_app > step_global`、`w_ctx > w_app > w_global`（打印具体数值）；
  - 同词学 1 次 vs 连续 5 次：权重与每次增量原始行（第 5 次增量 < 第 1 次、后者权重更大）；学到 10 次后增量 < 首次 1/4 的原始行；
  - Delete：App 层首击 > 第 2 击 > 第 3 击的扣减值、Global 层三击固定微调的数值、`del_app > del_global` 的系数行；
  - 分层优先：同一候选 Context 命中 / 仅 App 学过 / 仅 Global 学过的名次与标记原始行（Context 带 `1●`，其余不带）；
  - 兼容：旧格式 `weights.tsv` 读入后 `huixin-learn-report --dir <tmp> --tsv` 原始行；App 桶落盘文件与重开进程读回后的权重/名次行；
  - 回归：回放 `full` 与 `session` 前后 `commits/top1/top3/avg_rank/miss` 行；b271 `--scenario single` / `frequency` 原始行；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；`./scripts/build.sh --deb` 出包路径；`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行；`bash scripts/check-cli-selftest.sh`、`./build/huixin-learn-probe`、`./build/huixin-unlearn-probe`、`./build/huixin-learn-report-probe` 末行；`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–7。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 18 轮，构建最多 3 次。**第 10 分钟前先建 `docs/verification/b272.md` 骨架**（节标题 + 口径写满），
再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
