# 任务：给回放器加报表比对（task-b47，Closes #370）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

合并门禁要求「main 上 rank≤3 的事件在分支上必须仍在 ≤3，位移清单条数为 0」。现在只能把两份
`--report` 报表用 `paste` 拼起来人工数第 7 列，几百行靠眼睛看，漏一条就是一次错误合并。

## 已核实事实

- `tools/replay.cpp:497` 起的 usage 里已有 `--report <tsv>`、`--report-detail`、`--diff session|full`；
  `--diff` 的实现（`RunCapture`，`tools/replay.cpp:448`）只能在同一份日志上比 base 与某个 mode。
- 报表头在 `tools/replay.cpp:1049`：`keys pinyin text logged_rank base_rank session_rank`，
  全量跑再加 `full_rank`（第 7 列）。`--report-detail` 的附加列都在 `full_rank` 之后，第 7 列不变。
- 名次 `0` 起算，`-1` 表示这条没定位到（`tools/replay.cpp:448` 注释）。
- `--report` 的行序与日志事件顺序一致，同样的日志、同样的 mode 两次跑出来逐行相同。
- 汇总行也写进报表末尾（`events top1_all top3_all mrr_all` 四列），比对时必须跳过或按列名识别。

## 要做

1. `tools/replay.cpp` 加 `--report-diff <a.tsv> <b.tsv>` 与 `--col full_rank|base_rank|session_rank`
   （默认 `full_rank`）。给了 `--report-diff` 就不要求 `--log`，直接比文件、跑完退出。
2. 读两份报表，按表头找列下标，不认死列位置。行数不同、或逐行 `keys`+`pinyin`+`text` 不一致 →
   stderr 一行 `report-diff: 第 N 行不一致`（或行数不一致）并 `exit 2`，**不打印任何统计**。
3. 统计并输出，顺序固定：
   `rows=`、`a_top1= a_top3= a_miss=`、`b_top1= b_top3= b_miss=`、
   `moved_out_of_top3=`（a 侧 ≤2 且 b 侧 >2 的条数）。
4. `moved=` 明细：|Δ|≥2 或跨过 0 / 2 边界，按 |Δ| 降序，逐条
   `keys=… text=… a=<n> b=<n>`。`-1` 参与比较，展示成 `-1`。
5. `--report-diff-selftest`：临时目录造两份小报表，断言上面全部数字；再造一组行数不一致、
   一组同行数但 `text` 不同的报表，断言 `exit 2`。断言失败 `exit 1`。
6. `docs/DEVELOPMENT-PROCESS.md` 的门禁表里补一行：比对用 `--report-diff`，不许人工数。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `--report` 的列与顺序、不改任何回放口径、不改 `src/`。
- 不改 `VERSION`（本单只动工具）；不碰 `.cc/` 下的运行态文件。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/replay.cpp` 的 `--report-diff` / `--col` / `--report-diff-selftest`。
- `docs/DEVELOPMENT-PROCESS.md` 门禁表新增一行。
- `docs/verification/b47.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-replay --report-diff-selftest` 的完整输出与 `echo $?`；
  - 真实日志上两次 `--mode full --report`：一次 `--weights-dir build/m9-weights`，一次指向一个空目录
    （同一份日志、行数一致、只有 `full_rank` 不同），再跑 `--report-diff` 的完整输出（能看到真实位移）；
  - 同一份日志跑两次、`--report-diff` 输出 `moved=0 moved_out_of_top3=0` 的完整输出；
  - 行数不一致时 `exit 2` 的那一次的 stderr。
- `## 4. 结论` 一节逐条核对上面六条要求。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 24 轮，构建最多 3 次。第 6 轮前必须让 `--report-diff-selftest` 跑起来，第 15 轮前 `docs/verification/b47.md`
要有骨架与第一段原始输出；到 24 轮只交判死说明（写清差哪一条、卡在哪一行）。
