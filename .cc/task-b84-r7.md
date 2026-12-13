# 任务：B84 第 7 轮——补 p99 实测窗口 + 修 lint（b84-r7，Refs #467）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第 6 轮 PR #586（`b15ef84`）打回，只有两条，都在文档，**本轮仍不动 `src/`**：

1. #467 的 p99 ≤ 8.00 ms **零数据**：`docs/verification/b84-r6.md` §3.9 全文只有
   「perf 部分见下节，测量窗口与逐轮结果在完成后补齐。」——没有下一节；§4.2 只有
   「待 perf 测量。」；§5 只有「待 perf 测量完成。」。任务单写死「收尾不留（待填）」
   「出（待填）即判废」，且这是连续第 3 轮因同一条被打回（r3 → r5 → r6）。
2. CI `lint` 的 `docs 路径脱敏` 红：`docs/verification/b84-r6.md:69` 写了
   `E=/home/zwy/.hermes/cache/scratch/tmp.Dok2iyKqGL`。该步只放行
   `~/.local/opt/huixin-deps/` 与 `~/.local/share/qingjian/`，其余 `~` 下点目录一律
   用 `$E` 之类的变量名代替。

功能面连续两轮复核通过：冷启动 `wrzs` / `wurzs` 的 `无人值守` 均名次 1、热数据 md5 不漂、
`--mode full` 逐行 `worse=0`、`holdout 0.2` `top1=0.889 top3=0.945`、
`cases 34/34`、`session 37/37`、`split 13/13`、`check-deb 36/36`。

## 已核实事实

- 代码起点仍是 `4333a14`（PR #582 分支 `task/task-b84-r3-1213104437` 保留在远端）：
  ```bash
  git fetch -q origin task/task-b84-r3-1213104437
  git checkout FETCH_HEAD -- VERSION src/core/correction.cpp src/core/correction.h tools/split_probe.cpp
  ```
- `4333a14` 的 `VERSION` 是 `0.3.3`，`origin/main` @ `b93b188` 是 `0.3.2`。开工时现读
  `origin/main` 的 `VERSION`：若已 ≥ `0.3.3`，把接回后的第三位改成 `main + 1`，只动第三位。
- 审查在本机 12:31–12:37（1 分钟负载 2.24–2.72）用已编好的 `b15ef84` 与
  `origin/main` 交替 `--repeat 3` 实测四对，**两侧全 `gate=0`**：
  ```text
  本单 worst_p99 = 8.62 / 9.07 / 9.07 / 9.19 ms
  main worst_p99 = (首轮截断) / 8.72 / 8.90 / 8.79 ms
  ```
  负载来自桌面常驻进程（`windows` VM 约 43% CPU、chrome、vlc、molink-core），
  不是构建；`main` 自己也踩不到 8.00 ms。
- 热数据根默认 `~/.local/share/huixin`（`--keys` 用它），回放日志在
  `~/.local/share/qingjian/records/input-log.jsonl`，权重目录 `/tmp/b84r4-m9-weights`。
- `huixin-perf-probe` 的判定：`--gate-ms` 默认 8.00，输出 `worst_p99`、`rounds_over`、
  `gate`；退出码 1 表示有轮次超门槛。

## 要做

1. 第 1 次 Bash 之后立刻建 `docs/verification/b84-r7.md` 五节骨架（§1 口径、§2 改动点、
   §3 原始输出、§4 对照表、§5 结论），收尾不留「（待填）」「待 perf 测量」这类占位。
2. §3 每条命令**必须带全环境**：冷数据写 `XDG_DATA_HOME=$E`（先 `E=$(mktemp -d)`），
   热数据写清「默认数据根，已有 `wrzs` 学习记录」。`--segments` 冷、热各贴一次。
   重跑并贴：`--segments wrzs:8` / `wurzs:8`（冷热各一组）、冷启动 `--keys`、
   热数据 `--keys` 与 md5、`--mode full`、`--holdout 0.2` 的 `--report-diff --col full_rank`、
   20 条合法串 md5（与 main 逐行 `diff`）、`cases` / `session` / `split`、
   `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` + `./scripts/check-deb.sh`。
   不许直接搬第 6 轮的输出，自己跑一遍。
3. **perf（本轮核心）**：
   1. 每 60 s 看一眼 `uptime`，等到 1 分钟负载 < 1.0 才起测，最多等 40 分钟；
      每次 `uptime` 原样贴进 §3.9，注明确切时刻。
   2. main 侧用 `origin/main` 的独立 worktree 编出 `huixin-perf-probe`，与本单交替
      各 ≥3 轮 `--repeat 3`，贴起测前、收尾后的 `uptime`，逐轮贴 `worst_p99` / `gate`。
   3. 等不到 < 1.0 也**照测**：把交替实测四对原样贴出（含 `uptime` 与负载来源），
      §4.2 每轮写两栏——「绝对值 ≤ 8.00 ms 过 / 不过」「与同轮 main 差 ≤ 0.5 ms 过 / 不过」，
      §5 写「p99 未验证」并把可用窗口时段列出来交人工，**不许写成通过**。
   4. §3.9 末尾给一段「人工空闲窗口复测」命令块（三条命令，回放日志与权重目录写全，
      变量用 `$E` / `$W`），人工在停机时可直接复制执行补测。
4. 文档里不许出现家目录点目录绝对路径（`mktemp` 结果只写 `$E`，不写实际值）。写完自己跑
   一遍 CI 同款检查：
   ```bash
   git grep -nE '/home/[A-Za-z0-9._-]+/\.' -- docs || echo "clean"
   ```
   有命中就改。同时自查行尾空白与制表符（`lint` 会查）。
5. PR 正文摘 §3 与 §4，出「（待填）」即判废。

## 不许

- 不改 `src/`、`tools/`、`CMakeLists.txt`、`data/`；`git diff 4333a14 -- src tools CMakeLists.txt data`
  必须为空（`VERSION` 除外，按上面规则只动第三位）。
- 不改 `docs/verification/b84-r3.md`、`b84-r5.md`、`b84-r6.md`（只读）。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不许放宽 8.00 ms 判定线；不许把忙机数字写成通过或「只作参考」；不改第二位、不打 tag。
- 代码、注释、提交信息、文档里不出现代理/IDE 工具名。

## 交付物

- `docs/verification/b84-r7.md`：五节齐；§3.9 有窗口时刻、`uptime`、逐轮数字，或「未验证」
  说明 + 人工复测命令块；§4.2 逐轮双栏判过/不过；§5 逐条对照 #467 验收点写「过 / 不过 / 未验证」。
- 代码与 `4333a14` 逐字节一致（`VERSION` 按碰撞规则取 `main + 1`）。
- `git grep -nE '/home/[A-Za-z0-9._-]+/\.' -- docs` 无输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

墙钟 60 分钟（含最多 40 分钟等空闲窗口）。`./scripts/build.sh` 最多 2 次（一次普通、一次 `--deb`）。
第 5 分钟前文档骨架落地，第 30 分钟前功能探针全部贴完，剩余时间测 perf、写结论。
