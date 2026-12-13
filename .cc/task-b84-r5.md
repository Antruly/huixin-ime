# 任务：B84 第 5 轮——只补验收文档与 PR 正文（b84-r5，Refs #467）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第 4 轮（PR #582，分支 `task/task-b84-r3-1213104437`，commit `4333a14`）代码已按第 4 轮方向改完：
缩写路径只在「切成 ≥4 段且中间段是单字母」时生成，`--segments wrzs:8` / `wurzs:8` 不超名额、
仍含 `wu'r'z'shou`，冷启动 `wrzs` / `wurzs` 名次 1，热数据 md5 不漂。

判废只有一条：`docs/verification/b84-r3.md` 只有 44 行骨架，§2–§5 与 PR 正文「## 验证」全是
「（待填）」，撞上第 4 轮第 4 条「提交里出现（待填）即判废」。本单**不动 `src/`**，只把真实输出写进文档。

## 已核实事实

- 代码起点是 `4333a14`（PR #582 已关闭，分支保留在远端）。本轮从它接回，不改一行：
  ```bash
  git fetch -q origin task/task-b84-r3-1213104437
  git checkout FETCH_HEAD -- VERSION src/core/correction.cpp src/core/correction.h tools/split_probe.cpp
  ```
  该 commit 在 CI run `49060390943` 上 build（22.04 / 24.04）、lint、version-bump 全 SUCCESS。
- `VERSION` 接回后是 `0.3.3`；`origin/main` 是 `0.3.2`，不撞号，开工现读复核。
- 第 4 轮运行日志 `.cc/logs/cc-task-b84-r3.md-1213104437.log` 末尾有三对 perf
  （main 9.19 / 8.10 / 11.99 ms，本单 8.43 / 9.48 / 10.07 ms，load 4.26–4.53）。
  **只作线索，不许照抄**，本轮必须自己重跑。
- 现有 `docs/verification/b84-r3.md` 只有骨架（44 行，§2–§5 全空），本轮新写 `docs/verification/b84-r5.md`。

## 要做

1. 第 1 次 Bash 之后立刻建 `docs/verification/b84-r5.md` 五节骨架（节标题 + 口径写满），
   之后每条探针输出逐条追加，收尾不留「（待填）」。
2. 重跑并贴原始输出（命令与参数照抄，数字原样贴）：
   - `--segments wrzs:8` / `--segments wurzs:8`：`count<=8` 且含 `wu'r'z'shou`；
   - 冷启动（`XDG_DATA_HOME=$(mktemp -d)`）`--keys wrzs` / `--keys wurzs`：`无人值守` 名次 1；
   - 热数据（真实数据根）`wrzs` / `wurzs` md5 与 main 相同；
   - `--mode full`、`--mode holdout`、20 条合法串 md5、cases、session、split；
   - `./scripts/build.sh` 末尾 8 行；`./scripts/build.sh --deb` + `./scripts/check-deb.sh` 的 total/pass/fail。
3. perf 对照：在 `origin/main` 的独立 worktree 里编出 `huixin-perf-probe` 当 main 侧，
   与本单交替各 ≥3 轮 `--repeat 3`，前后各贴一次 `uptime`。判据：本单每轮 `worst_p99` 与
   main 各轮均值的差 ≤ 0.3 ms，且没有单轮高出 > 0.5 ms；单轮数字 > 8.00 ms 在负载 > 1.0 时只作参考。
4. PR 正文必须摘 §3 与 §4，出现「（待填）」即判废。

## 不许

- 不改 `src/`、`tools/`、`CMakeLists.txt`、`data/`；`git diff 4333a14 -- src tools CMakeLists.txt data` 必须为空。
- 不改 `docs/verification/b84-r3.md` 之外的既有文档。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 代码、注释、提交信息、文档里不出现代理/IDE 工具名。

## 交付物

- `docs/verification/b84-r5.md`：§1 口径、§2 改动点（一句话说明本轮只接回 `4333a14`，无新代码）、
  §3 原始输出（上面全部命令逐条）、§4 冷/热与 perf 对照表、§5 结论逐条核对验收点。
- 代码与 `4333a14` 逐字节一致。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

墙钟 30 分钟。`./scripts/build.sh` 最多 2 次（一次普通、一次 `--deb`）。
第 5 分钟前文档骨架落地，第 15 分钟前功能探针全部贴完，第 25 分钟前 perf 三对与结论写完。
