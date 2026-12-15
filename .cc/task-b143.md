# 任务：学习报告加 JSON 输出 `--json`（task-b143，Closes #802）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-learn-report` 已有文本表、`--tsv` 和单文件 HTML（b141），但没有机器可读输出：
脚本要算「哪些词被提权」只能解析 TSV，HTML 里文本还被转义。本单只给这一个工具加 `--json`
与对应探针断言，不动引擎、不动学习数据、不改 VERSION。

## 已核实事实

以下均在 `origin/main 01e167a`（`VERSION=0.3.39`）的干净 worktree 里 `./scripts/build.sh` 后复现。

- 选项与解析：`tools/learn_report.h:23-36` 的 `Options` 有 `dir` / `limit=20` / `pattern` /
  `suppressed=false` / `tsv=false` / `html`，无 JSON 开关；
  `parseArgs()` 在 `:197-286`，`:254` 认 `--tsv`，`:256-268` 认 `--html` 与 `--html=`，
  `:282` 只拦 `--tsv` 与 `--html` 同用（报 `--tsv 与 --html 不能同时使用` 退 2）。
- 入口 `tools/learn_report.cpp:71-115`：缺数据（`Missing`）时 HTML 分支写空报告并退 0，其余打印
  `没有学习数据：<路径>` 退 0；`Ready` 时 `--html` 取 `listEntries()` 与 `listSuppressions()`
  两表经 `select()` 后写文件，`--tsv` 走 `writeTsv(std::cout, selected)`，否则 `writeTable(...)`。
- `select()` 在 `tools/learn_report.h:360`，`writeTsv()` 在 `:413`，`writeHtml()` 在 `:424`，
  `writeHtmlFile()` 在 `:488`；HTML 转义函数 `detail::escapeHtml()` 在 `:150`。
- 现状实测（未改动代码就是红的）：

```text
$ ./build/huixin-learn-report --json
huixin-learn-report: 不认识的选项: --json
用法: huixin-learn-report [选项] [键串]
...
rc=2

$ ./build/huixin-learn-report-probe | tail -1
total=61 pass=61 fail=0
```

- 夹具：`tools/learn_report_probe.cpp` 用 `build/learn-report-probe-fixture` 与
  `build/learn-report-probe-empty`，`runArgsChecks()` / `runEmptyChecks()` / `runHtmlChecks()`
  都在同一进程里断言，不起子进程；`main()` 末尾汇总 `total=<n> pass=<n> fail=<n>`。

## 要做

1. **选项**：`Options` 加 `bool json = false;`；`parseArgs()` 认 `--json`；与 `--tsv` 或
   `--html`/`--html=` 同时用报 `ParseStatus::Error`，error 写清不能同用（退出码由入口按
   现有 `Error` 分支退 2）。`helpText()` 补 `--json` 一行与「两组输出开关不能同用」。
2. **JSON 渲染**：在 `tools/learn_report.h` 加
   `writeJson(std::ostream &out, const std::vector<LearnedRecord> &entries, const std::vector<LearnedRecord> &suppressed, const Options &options)`：
   - 输出一个 JSON 对象 `{"entries":[...],"suppressed":[...]}`，末尾换行；两节都先过
     `select()`（`--pattern` / `--limit` 同口径；`--suppressed` 不影响）。
   - 每条记录字段固定且按此序：`pattern` `target` `w` `nEff` `sessions` `source`
     `first` `last`；`w` 用四位小数数字（同 `writeTsv` 的 `%.4f`），`nEff`/`sessions`
     为整数，其余为字符串。
   - 字符串字段做 JSON 转义：`"` → `\"`、`\` → `\\`、控制字符 `0x00-0x1f` → `\u00XX`
     （`\n`/`\t` 可用短转义），其余字节（含 UTF-8）原样输出；不许依赖外部 JSON 库。
   - 不出现多余字段、不出现 `NaN`/`inf`。
3. **入口**：`main()` 在 `options.json` 为真时把 `listEntries()` 与 `listSuppressions()`
   两表交 `writeJson(std::cout, ...)`，退 0；`Missing` 分支也直接输出
   `{"entries":[],"suppressed":[]}` 退 0（不建目录、不写盘、不打「没有学习数据」那句）。
   保持只读：不 `flush()`、不建目录、不改 `weights.tsv` / `undo.tsv`。
4. **探针**：`tools/learn_report_probe.cpp` 补断言（沿用 `check()` 与现有夹具）：
   - `parseArgs({"..."})`：`--json` 单独可用、`--json --tsv` 与 `--json --html x` 报错；
   - `writeJson` 对夹具两表输出：以 `{"entries":[` 开头、两节条数正确、字段序与字段数正确、
     `--limit 1` 与 `--pattern` 过滤生效、缺数据时给空两表；
   - 含引号/反斜杠/换行的 `target` 经 `writeJson` 后是合法转义（断言出现 `\"` 与 `\\`，不出现裸换行）。
   `total` 会增加，原有 61 条断言一条不许删或改期望。
5. 文档 `docs/verification/b143.md` 按模板写全，§3 贴：`huixin-learn-report-probe` 末行、
   `--json` 在夹具上的原始输出（含一条带引号的目标）、`--json --tsv` 与 `--json --html x` 的
   stderr 与退出码、空数据根下的输出、`./scripts/build.sh` 末尾 8 行。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`；只动
  `tools/learn_report.h`、`tools/learn_report.cpp`、`tools/learn_report_probe.cpp`、
  `docs/verification/b143.md`。
- 不加外部依赖，不调用 python/jq，不碰 `~/.local/share/huixin` 真实数据。
- 文档里不写 `/home/<用户名>/…` 绝对路径（脱敏写 `~/…`），不出现代理/IDE 工具名。

## 交付物

- `tools/learn_report.h` / `tools/learn_report.cpp` 的改动与 `tools/learn_report_probe.cpp` 新断言。
- `docs/verification/b143.md`，必须有 `## 3. 原始输出`：
  - `huixin-learn-report-probe` 逐行或末行 `total=… pass=… fail=…`；
  - 夹具上 `./build/huixin-learn-report --dir <夹具> --json` 的原始输出；
  - `--json --tsv` 与 `--json --html x` 的 stderr 与 `rc=`；
  - 空数据根 `--json` 的输出与 `rc=`；
  - `ls` 证明运行前后 `weights.tsv` / `undo.tsv` 字节数不变。
- `## 4. 结论` 逐条核对上述 4 项与只读不变。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 3 次。**第 3 次 Bash 之前先建 `docs/verification/b143.md` 骨架**（节标题 + 口径写满），
**第 8 轮之前必须改过 `tools/learn_report.h`**。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
