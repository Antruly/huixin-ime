# 任务：性能探针补「最差轮」与门槛判定行（task-b69，closes: no）

Refs #183 / #53。只做一件事：`huixin-perf-probe` 在 `--repeat N` 时除了中位数，
再打**最差一轮**和一行**机读判定**，让 p99 门槛不再靠人挑口。不动测量路径。

## 背景

b62 对账时 p99 这项判不下来（`docs/verification/b62.md` §4.1）：首轮 8.14 ms、22 轮中位 7.40 ms、
19/22 轮在 8.00 ms 内、最大 8.54 ms。现在探针只把**中位数**打 stdout，最差值只在 stderr 的
`round=` 行里，验收时要人肉翻 22 行再自己判——这正是「口径分歧」的来源。
本单把它做成一行可判定的输出：最差轮、超门槛轮数、gate 值、退出码。

## 已核实事实（`origin/main` = `cae16e8`，`VERSION=0.2.44`）

- `tools/perf_probe.cpp:33-38` `struct Options`：现有 `logPath` / `repeat` / `limit` / `help`。
- `:311-317` `printRound()`：每轮往 **stderr** 打
  `round=<r>/<N> p50=<ms>ms p95=<ms>ms p99=<ms>ms first_p50=<n> first_p95=<n> none=<n>`。
- `:366-389` 收尾往 **stdout** 只打一行中位数：
  `keys=<n> samples=<n> p50=<ms>ms p95=<ms>ms p99=<ms>ms first_p50=<n> first_p95=<n> none=<n> commits=<n>`。
- `:29-31` 退出码：`kExitOk=0`、`kExitArg=2`、`kExitUnavailable=3`；**目前没有「未达标」这一档**。
- `:278-288` 是 `--repeat` 的解析写法（`--repeat N` 与 `--repeat=N` 两种），`:289-300` 是 `--limit`。新参数照这个写法。
- 该探针没有自动化回归（`tests/` 下没有 perf 用例，`.github/workflows` 也不跑它），验收靠输出原文。
- 现测（`tests/replay/sample.jsonl --repeat 3`）三行 `round=` 与收尾行都在，中位 p99 与最差轮差 0.3–1.0 ms。

## 要做

1. `tools/perf_probe.cpp` 加常量 `kExitGate = 1`（未达标专用），并在文件头注释的退出码那行补上它。
2. `Options` 加 `double gateMs = 8.00;`，参数 `--gate-ms <ms>`（同时支持 `--gate-ms=<ms>`）：
   取值必须 `0.01 <= v <= 1000`，否则按参数错退 2 并打 `--gate-ms 取值须在 [0.01,1000]`。
   `--help` / `printUsage()` 的用法行同步补 `[--gate-ms MS]`。
3. 每轮收集后（`rounds` 已齐、打中位数那一行**之后**）向 stdout 追加**恰好一行**，字段顺序固定：

```text
worst_p99=8.54ms worst_round=7/22 worst_first_p95=41 gate_ms=8.00 rounds_over=3 gate=0
```

   - `worst_p99` 取各轮 `p99` 最大值（`std::setprecision(2)`、`std::fixed`，与既有行一致）；
   - `worst_round` 是取到最大值的**第一个**轮的序号与总轮数；
   - `worst_first_p95` 取该轮的 `firstP95`（整数，四舍五入，与既有写法一致）；
   - `rounds_over` = p99 **严格大于** `gate_ms` 的轮数；
   - `gate` = 1 当且仅当 `rounds_over == 0`。
4. 退出码：`gate=0` 时返回 `kExitGate`（1）；`gate=1` 仍返回 `kExitOk`。
   `--repeat 1` 也要打这一行（最差轮就是那一轮）。
5. `VERSION` 第三位 +1（现 `0.2.44` → `0.2.45`；若已被别单抬过就顺延，`git show origin/main:VERSION` 先看）。

## 验收（逐项贴原始输出）

| 项 | 要求 |
|---|---|
| 新行格式 | `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 5` 贴 stdout 全部行；`worst_p99` 必须等于 5 行 stderr `round=` 里 p99 的最大值（数字对得上） |
| gate=1 | 同一条命令加 `--gate-ms 1000`，最后一行 `gate=1`，`echo $?` 为 0 |
| gate=0 | 同一条命令加 `--gate-ms 0.01`，`gate=0`、`rounds_over=5`，`echo $?` 为 1 |
| 单轮 | `--repeat 1` 也要出 `worst_round=1/1` 那一行 |
| 参数校验 | `--gate-ms 0`、`--gate-ms abc`、`--gate-ms 2000` 三种都退 2，贴 stderr 原文 |
| 既有输出未变 | `--repeat 3` 的 3 行 `round=` 与中位数行**逐字**与改动前一致：贴改动前（`git stash` 前后各跑一次，或对比 `git show origin/main:tools/perf_probe.cpp` 编出来的二进制）与改动后两段 |
| 构建与打包 | `./scripts/build.sh` 通过、`./scripts/build.sh --deb` 出包、`./scripts/check-deb.sh` ≥ 35/35，贴 `total=/pass=/fail=` 行 |
| 回归 | `huixin-probe --cases tests/correction/cases.tsv`、`huixin-session-probe --cases tests/session/cases.tsv` 的 `total=/pass=/fail=` 行，`fail=0` |

## 不许

- 不许改 `runRound()`、`percentile()`、`loadCommits()` 的测量逻辑；不许改 stderr 的 `round=` 行与 stdout 中位数行的任何字段。
- 不许加 `--write` / `--out` 之类写盘功能（探针只读）。
- 不许改 `tools/replay.cpp`、`src/`、`data/`、`tests/` 的期望值。
- 不许为了「让 gate=1」调 `--log` 或采样；判定就是判定。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`；不许跑 `fcitx5`、`dpkg`、`apt`。
- 文档、注释、提交信息里不出现任何代理/IDE 工具名。

## 交付物

- `tools/perf_probe.cpp` 的改动 + `VERSION`。
- `docs/verification/b69.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - 上面每条验收命令的 stdout/stderr 原文，含 `echo $?`；
  - 改动前后「既有输出未变」的两段对比；
  - `./scripts/build.sh` 末尾 8 行、`check-deb` 的汇总行、两个探针的 `total=/pass=/fail=` 行。
- `## 4. 结论`：逐条核对上表 8 项，并写明「以后 M9-f 的 p99 判定用哪一行、看哪个字段」。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可。**

## 预算

最多 3 轮，构建最多 3 次。第 1 轮必须把新行与退出码做出来（先不管 `--gate-ms` 校验）；
第 2 轮补校验与 `--help`；第 3 轮只补文档与对比。到预算没做完就停，写明差哪一项。
