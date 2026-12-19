# 任务：b271——一次选择就让该词在全局学习里前移（task-b271，Closes #1200）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

用户实测：打 `cha` 选第 3 位「差」，下次再打 `cha`「差」还在第 3 位，只有会话贪心多次才学得进去；全局学习像是没有。用户要：一次选择就让全局权重产生可见位移（同会话与重开进程都进前 2），全局只调排序不置顶，贪心仍最高优先。

## 已核实事实

- 全局选择增量：`GlobalLearner::recordSelectionLocked()`（`src/core/global_learner.cpp:613-668`），`delta = ratio * etaSelect / sqrt(picks)`；`LearnConfig` 默认 `etaSelect=0.004`、`wMax=1.0`、`halfLifeDays=30.0`、`maxTargetsPerPattern=8`（`src/core/global_learner.h:23-40`）。第一次选择后 `w=0.004`，同会话同对只计一次。
- 提位：`GlobalLearner::promotionLevel()`（`src/core/global_learner.cpp:1082-1115`），`source=="select"` 时 `sessions>=3` 才给 1、`sessions>=5` 才给 2，选一次是 0。
- 排序打分：`SessionRanker::rank()`（`src/core/session_rank.cpp:1192-1197`）`base + 0.20*source + 0.60*session - 0.50*penalty + 0.50*global + 1.70*context - 0.35*suppress`；常量见 `src/core/session_rank.cpp:21-23`、`src/core/session_rank.h:363-381`。
- 提位落点：`session_rank.cpp:1242-1262`，level 1 挪到下标 1（前 2），level 2 挪到 0；提位不设置 `retop_`，不带 `●`。`●` 只来自重打/上下文置顶（`pinyin_core.cpp:4306-4313`、`session_rank.cpp` 的 `retop` 表）。
- 干净选择：`SessionTracker::queueSelection()`（`src/core/session_rank.cpp:1517-1560`）只收 `index>0 && count>=2`；`kSelectionSettle=5s`（`session_rank.cpp:47`）；`dirtySelections()`（`:1564`）在退格/删除时清空待定；`settlePendingSelections()`（`:1572`）转正；引擎在 `src/fcitx5/huixin.cpp:462/489/700/713/846` 取走选择并 `noteSelection()`。
- 现有探针基线：`./build/huixin-learn-probe --scenario frequency --dir build` 输出 `picks=1 rank_before=7 rank_after=7 ok=1`、`picks=3 rank_after=1`、`picks=5 rank_after=0`、`picks=7 rank_after=0`、`total=4 pass=4 fail=0`（`tools/learn_probe.cpp:683` 起，`runFrequency`）。
- 回放基线：`./build/huixin-replay --log tests/replay/full.jsonl --mode full --weights-dir tests/replay/full-weights` → `commits=29 top1=0.897 top3=1.000 avg_rank=0.138 miss=1`；`--mode session` → `top1=0.241 avg_rank=1.207`。
- `huixin-learn-report --dir <dir> --tsv` 列 `pattern target w nEff sessions source first last`（`tools/learn_report.cpp`），可查权重。

## 要做

1. 先把基线量出来：在 `tools/learn_probe.cpp` 加一个可测 `cha`/「差」的场景（例如 `--scenario single --keys cha --target 差`，或固定场景），打印选前名次 `rank_before`、选一次后同会话名次 `rank_after_same`、从盘上新读一份 `GlobalLearner` 后名次 `rank_after_reload`、以及该词 `w` 与本次增量；`rank_before` 必须 ≥1，原基线写进验收文档。
2. 让**一次干净选择**就产生可见位移：`promotionLevel()` 对 `source=="select"` 首次选择给 1（进前 2），累积后给 2（第 1）；必要时同时调整全局打分/增量。目标：`cha`/「差」选一次后 `rank_after_same <= 1` 且 `rank_after_reload <= 1`，现有 `--scenario frequency` 的 `picks=1` 也要 `rank_after<=1`（`picks=3/5/7` 仍满足原断言）。权重调参要留痕：改了什么常数、从多少到多少，写进验收文档。
3. 分工明确：贪心/上下文置顶保持现状（命中带 `●`）；全局学习只调排序，不写 `retop`、不给候选加 `●`。探针分别断言：全局学过一次的候选名次≤1 且标签不是 `●`、`retop` 为空；原有 `huixin-retop-probe`、`huixin-session-probe` 等仍全过。
4. 全局与贪心共用同一套「干净才学」口径：待定（pending）期间退格/删除 → 本次不学（全局与局部都不记）；换候选只学最后上屏那个；5 秒结算。补探针断言并各贴一行结果，不允许两条通道各写一套判定。
5. 跨进程持久：`flush()` 后从同一数据根新建 `GlobalLearner` 读盘，权重与名次保持；证明不是只在会话内存里生效。
6. 权重可解释：验收输出里能看到该词 `w / picks / sessions`（用 `huixin-learn-report --dir <tmp> --pattern cha --tsv` 或探针行打印）。
7. 回归不倒退：`--scenario frequency` 全过；回放 top1 下降不超过 0.002、miss 不增加（贴前后原始行）；`./scripts/build.sh`、`--deb` + `check-deb.sh`、`check-cli-selftest.sh`、`./build/huixin-learn-probe --cases tests/global/cases.tsv` 全过。`VERSION` 第三位 +1。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/probe.cpp`、`tools/replay.cpp`、UI/面板/打包脚本；不改无关词库与配置。
- 不取消「同会话同对只计一次」「1/sqrt(n) 收缩」「半衰期衰减」「退格作废」等已有保护；不把全局提位改成 `retop` 或 `●`。
- 不碰真机桌面、`~/.config/fcitx5/`；不碰 `fcitx5` / `dpkg` / `apt` / `systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查），临时路径脱敏成 `<tmp>`。

## 交付物

- `src/core/global_learner.{h,cpp}`（必要时 `src/core/session_rank.*`、`src/fcitx5/huixin.cpp`）与 `tools/learn_probe.cpp` 的改动，`VERSION` 第三位 +1。
- `docs/verification/b271.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat` 与 `cat VERSION`；
  - 改前基线：`./build/huixin-learn-probe --scenario single --keys cha --target 差 --dir build` 原始行（含 `rank_before`），以及 `--scenario frequency` 原始输出；
  - 改后：`cha`/「差」`rank_before`、`rank_after_same`、`rank_after_reload`、权重 `w` 与增量原始行；标签非 `●` / `retop` 为空那一行；退格作废（全局与局部各一行）；`huixin-learn-report --dir <tmp> --pattern cha --tsv` 原始行；
  - 回放前后：`./build/huixin-replay --log tests/replay/full.jsonl --mode full --weights-dir tests/replay/full-weights` 与 `--mode session` 的 `commits/top1/top3/avg_rank/miss` 行，两侧都贴；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；`./scripts/build.sh --deb` 出包路径；`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行；`bash scripts/check-cli-selftest.sh` 末行；`./build/huixin-retop-probe`、`./build/huixin-session-probe`、`./build/huixin-learn-probe --cases tests/global/cases.tsv` 末行；`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–7（含调参留痕）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 14 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b271.md` 骨架**（节标题 + 口径写满），
再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
