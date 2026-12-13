# 任务：B84 第 6 轮——补正确的证据口径 + 空闲窗口 p99（b84-r6，Refs #467）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第 5 轮（PR #584，commit `5fd604c`）代码与 `4333a14` 逐字节一致，本机复跑功能面全过：
冷启动 `wrzs` / `wurzs` 的 `无人值守` 均名次 1，热数据 md5 不漂，`--mode full` 逐行
`moved=1 worse=0`（`dygwei` 61→59），`--mode holdout 0.2` `top1=0.889 top3=0.945`
`avg_rank` 0.655（main 0.658），`cases 34/34`、`session 37/37`、`split 13/13`、
`check-deb 36/36`。

判废只有三件，都在文档，**本轮仍不动 `src/`**：

1. `docs/verification/b84-r5.md` §3.1 贴的是 `$ ./build/huixin-probe --segments wrzs:8`
   （默认数据根），输出却是冷数据那份。按原命令复跑（热数据，已有 `wrzs → 无人值守`）
   实际是 `6 r'si` / `7 r'su`，`wurzs` 是 `6 wu'r'su` / `7 wu'r'zai`，没有
   `wu'r'z'shou`——热数据下缩写路径按 `learned_key skips_abbrev` 不再补，属设计行为，
   但文档没写环境就把两条输出挂错了命令。
2. #467 的 p99 硬指标没验证：§3.9 九对里本单八轮 `worst_p99` 8.15–12.02 ms、`gate=0`，
   §5 写「不作定论」。忙机（load 6–7.5）上 main 侧同样全 `gate=0`，测不出改动影响。
3. 任务单 §1 的 perf 判据（每轮与 main 均值差 ≤ 0.3 ms、无单轮高出 > 0.5 ms）与
   §4.2 表里第 7 轮 `+1.82`、第 8 轮 `+0.81` 自相矛盾，§5 没认。

## 已核实事实

- 代码起点仍是 `4333a14`（PR #582 分支 `task/task-b84-r3-1213104437` 保留在远端）：
  ```bash
  git fetch -q origin task/task-b84-r3-1213104437
  git checkout FETCH_HEAD -- VERSION src/core/correction.cpp src/core/correction.h tools/split_probe.cpp
  ```
- `4333a14` 的 `VERSION` 是 `0.3.3`，`origin/main` @ `1813437` 是 `0.3.2`。开工时现读
  `origin/main` 的 `VERSION`：若已 ≥ `0.3.3`，把接回后的第三位改成 `main + 1`，
  只动第三位。
- 热数据根默认 `~/.local/share/huixin`（`--keys` 用它），回放日志在
  `~/.local/share/qingjian/records/input-log.jsonl`，权重目录 `/tmp/b84r4-m9-weights`。
- 本机 p99 受同机其他负载影响：本轮审查时 `ffmpeg` 单进程 405% CPU、load 7.07–7.47，
  `huixin-perf-probe` 两侧全 `gate=0`（11–13 ms）。空闲窗口才测得出 8.00 ms 线。
- 审查给的复跑原始输出（可直接引用，但要自己再跑一遍核对）：
  ```text
  $ ./build/huixin-probe --segments wrzs:8        # 热数据
  6	r'si	rule=segment
  7	r'su	rule=segment
  count=8
  $ XDG_DATA_HOME=$E ./build/huixin-probe --segments wrzs:8   # 冷数据
  6	wu'r'z'shi	rule=segment
  7	wu'r'z'shou	rule=segment
  count=8
  ```

## 要做

1. 第 1 次 Bash 之后立刻建 `docs/verification/b84-r6.md` 五节骨架（§1 口径、§2 改动点、
   §3 原始输出、§4 对照表、§5 结论），收尾不留「（待填）」。
2. §3 每条命令**必须带全环境**：冷数据写 `XDG_DATA_HOME=$E`（并先 `E=$(mktemp -d)`），
   热数据写清「默认数据根，已有 `wrzs` 学习记录」。`--segments` 两种环境各贴一次，
   并写明热数据下缩写路径不补是 `learned_key skips_abbrev` 的设计行为。
3. 重跑并贴原始输出：`--segments wrzs:8` / `wurzs:8`（冷、热各一组）、冷启动
   `--keys wrzs` / `wurzs`、热数据 `--keys` 与 md5、`--mode full`、`--holdout 0.2` 的
   `--report-diff --col full_rank`、20 条合法串 md5（与 main 逐行 `diff`）、
   `cases` / `session` / `split`、`./scripts/build.sh` 末尾 8 行、
   `./scripts/build.sh --deb` + `./scripts/check-deb.sh` 的 total/pass/fail。
4. perf：先等到空闲窗口再测——每 60 s 看一眼 `uptime`，等到 1 分钟负载 < 1.0，
   最多等 40 分钟；起测前贴 `uptime`，做完再贴一次。main 侧用 `origin/main` 的独立
   worktree 编出 `huixin-perf-probe`，与本单交替各 ≥3 轮 `--repeat 3`。
   **判据**：本单每轮 `worst_p99` 三次最差 ≤ 8.00 ms，且不比同轮 main 高出 > 0.5 ms；
   §4.2 每一轮都要写「过 / 不过」，不许出现「不作定论」或「只作参考」。
   整窗等不到负载 < 1.0：把每次 `uptime` 原样贴进 §3.9，§5 写「p99 未验证」并把窗口
   时段列出来交人工，**不许写成通过**。
5. PR 正文摘 §3 与 §4，出「（待填）」即判废。

## 不许

- 不改 `src/`、`tools/`、`CMakeLists.txt`、`data/`；`git diff 4333a14 -- src tools CMakeLists.txt data`
  必须为空（`VERSION` 除外，按上面规则只动第三位）。
- 不改既有文档（`docs/verification/b84-r3.md`、`b84-r5.md` 只读）。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不许把忙机数字当「参考」绕过硬指标；不许放宽 8.00 ms 判定线；不改第二位、不打 tag。
- 代码、注释、提交信息、文档里不出现代理/IDE 工具名。

## 交付物

- `docs/verification/b84-r6.md`：五节齐，§3 每条命令与输出一一对应且带环境，§4.2 逐轮判过/不过，
  §5 逐条对照 #467 验收点写「过 / 不过 / 未验证」。
- 代码与 `4333a14` 逐字节一致（`VERSION` 按碰撞规则取 `main + 1`）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

墙钟 50 分钟（含等待空闲窗口）。`./scripts/build.sh` 最多 2 次（一次普通、一次 `--deb`）。
第 5 分钟前文档骨架落地，第 20 分钟前功能探针全部贴完，剩余时间等空闲窗口测 perf、写结论。
