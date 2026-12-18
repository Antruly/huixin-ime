# 任务：b245——huixin-learn-report --quiet：文本只输出汇总行 total=<n>（task-b245，Closes #1117）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-learn-report` 默认文本模式打三块：首行「学习数据: <根> 表=entries 总数=<n>」、列头加每条一行、末行 `total=<n>`；脚本只要计数时得自己 `tail -1` 或数行。本单给 `learn-report` 补 `--quiet`：默认文本只输出末行 `total=<n>`，不出首行、列头与条目行；`--json` / `--tsv` / `--html` 加不加 `--quiet` 逐字节相同；`--quiet` 只认精确字面量、可重复、顺序不限，与 `--dir` / `--data-dir` / `--limit` / `--pattern` / `--source` / `--since` / `--suppressed` 任意组合，计数按同一筛选与 limit 口径。

## 已核实事实

- `origin/main` = `59f0c98`（b244 已合，`VERSION=0.3.110`；`./build/huixin-learn-report --selftest` 末行为 `total=17 pass=17 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.111`）；再跑 `./build/huixin-learn-report --selftest | tail -1` 现读 total，本单新增 3 条后总数 = 现读值 + 3（现为 20）。
- `tools/learn_report.h`（`origin/main`，动手前按符号名/文案 grep 复核）：
  - `struct Options` 第 24–40 行：字段 `dir` / `limit` / `pattern` / `source` / `since` / `suppressed` / `tsv` / `html` / `json`，本单加 `bool quiet = false;`。
  - `helpText()` 第 240 行起，`--suppressed` 说明在第 249 行，`--tsv` 在第 250 行；本单的 `--quiet` 行插在第 249 行之后、`--tsv` 之前。
  - `parseArgs()` 第 263 行起；`--suppressed` 分支在第 375 行，`--tsv` / `--json` 在第 377–380 行，未知选项分支在第 398 行（`不认识的选项: `）。
  - `writeTable(std::ostream &out, const std::vector<LearnedRecord> &records, const Options &options)` 第 520 行起：先打「学习数据: … 总数=N」，空集合打 `无条目\n` 后直接 return（不输出 total 行）；非空打表头、逐行、末行 `total=N\n`。
  - `writeTsv()` 第 554 行起、`writeJson()` 第 566 行起，均按 `select()` 后的集合输出。
- `tools/learn_report.cpp`：`runCli()` 第 28 行起；无学习数据分支第 59–71 行（json 写空两表；html 写空报告并打 `没有学习数据：<路径>`；其余打 `没有学习数据：<路径>` 退 0）；第 84–87 行是 json 分支；第 91 行 `const auto selected = lr::select(rows, options);`；第 104–108 行 `if (options.tsv) writeTsv else writeTable`。
- `selftest()` 第 213 行起：现有 `// 1.` 到 `// 16.`，第 568 行 `std::filesystem::remove_all(home, ec);` 是清理，第 569 行「临时根已清理」；新断言 17–19 追加在 `// 16.` 块之后、`std::filesystem::remove_all(home, ec);` 之前。夹具正向 5 条（`nihao` 2 条、`zg` 2 条、`shijie` 1 条）、抑制 1 条；`root2` 是另一份夹具（含 `only`）。
- 现有 `./build/huixin-learn-report --quiet` 把 `--quiet` 当未知选项：退 2、stdout 零字节、stderr 含 `不认识的选项: --quiet`。
- `scripts/check-cli-selftest.sh` 对 `huixin-learn-report` 只校验 `--version`、`--selftest` 末行 `total=N pass=N fail=0`、`--help`、未知参数退 2；`--quiet=1` 仍走未知选项分支。当前末行 `total=36 pass=36 fail=0`，`check-deb.sh` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `helpText()` 在 `--suppressed` 行后加一行：`"  --quiet           文本只输出汇总行 total=<n>\n"`；其它行文案与顺序不动。
2. `Options` 加 `bool quiet = false;`；`parseArgs()` 在 `--suppressed` 分支旁加 `else if (arg == "--quiet") { options.quiet = true; }`。只认精确字面量：`--quiet=1` 落入未知选项分支（退 2、stdout 零字节）；重复幂等、与其它选项顺序不限；不参与互斥检查（与 `--json` / `--tsv` / `--html` 组合都合法）。
3. 输出路径：`runCli()` 里 json / html / tsv 分支保持原样（`--quiet` 对它们无影响）；只在默认文本分支生效：`options.quiet` 为真时不调用 `writeTable`，改为 `out << "total=" << selected.size() << '\n';`（`--suppressed` 时 `selected` 已来自抑制表，同一行）。`selected` 为空时 quiet 仍输出 `total=0\n`；`selected` 非空时与 `writeTable` 末行逐字节相同。没有学习数据的 `Missing` 分支在任何输出模式下都不变（quiet 仍输出 `没有学习数据：<路径>\n`）；`Unreadable` 退 3 与错误信息不变。
4. `selftest()` 在现读基数上 +3 条（现为 17 → 20），编号 17–19，全部复用已有夹具 `root`（正向 5 条 / 抑制 1 条）与 `root2`：
   - 17. `--quiet` 文本与筛选：`cli({"--dir", root, "--quiet"})` 退 0、stderr 空、输出恰为 `total=5\n`，且等于不带 `--quiet` 文本输出的末行；`--quiet --limit 1` 输出恰为 `total=1\n`；`--quiet --pattern nihao` 输出恰为 `total=2\n`；`--quiet --suppressed` 输出恰为 `total=1\n`；不带 `--quiet` 的 `--pattern` 过滤输出末行对应一致；
   - 18. 边界与其它输出面：无学习数据根（已有的缺失路径）`--quiet` 退 0、输出与不带 `--quiet` 相同 `没有学习数据：…`；`--quiet --pattern no-such --dir root` 输出恰为 `total=0\n`、退 0；`--json --quiet` 与 `--json` 逐字节相同、`--tsv --quiet` 与 `--tsv` 逐字节相同、`--html <home 下新文件> --quiet` 写出的文件与不带 `--quiet` 写出的文件逐字节相同且 stdout 均为空；
   - 19. 参数面：`--quiet --quiet --dir root` 与 `--quiet --dir root` 逐字节相同；`--pattern nihao --quiet --dir root` 与 `--quiet --pattern nihao --dir root` 相同；`--quiet=1` 退 2、stdout 零字节、stderr 非空；`--help` 含 `--quiet` 与 `文本只输出汇总行 total=<n>` 字样，且 `--quiet` 行位于 `--suppressed` 行之后、`--tsv` 行之前。
   既有 17 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.110` → `0.3.111`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/learn_report.h`、`tools/learn_report.cpp`、`VERSION`、`docs/verification/b245.md` 之外的文件；不改 `--json` / `--tsv` / `--html` 输出字段与 `--help` 其它行文案；不改筛选、limit、退出码语义（除 quiet 文本路径的汇总行）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/learn_report.h` 的 `Options.quiet`、帮助行、`parseArgs` 的 `--quiet` 分支（文本 quiet 汇总可以放 `runCli`）。
- `tools/learn_report.cpp` 的 3 条新 `--selftest` 断言（总数 = 开工现读 total + 3）。
- `VERSION` 第三位 +1（现为 `0.3.110` → `0.3.111`）。
- `docs/verification/b245.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/learn_report.h`、`tools/learn_report.cpp`、`docs/verification/b245.md`）；
  - `cat VERSION` 与 `./build/huixin-learn-report --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-learn-report --selftest` 末五条 PASS 行与末行 `total=<基数+3> pass=<基数+3> fail=0`；
  - `./build/huixin-learn-report --help` 的完整输出（含 `--quiet` 行，位于 `--suppressed` 与 `--tsv` 之间）；
  - 真 CLI 演示（`mktemp -d` 造 5 条正向 + 1 条抑制的学习数据根）：同名 `--dir <根>`、`--dir <根> --quiet`、`--dir <根> --quiet --limit 1`、`--dir <根> --quiet --pattern nihao`、`--dir <根> --quiet --suppressed`、`--dir <根> --quiet --pattern no-such` 各贴原文与退出码；`--json` 与 `--json --quiet` 各贴 sha256（逐字节相同）；`--tsv` 与 `--tsv --quiet` 各贴 sha256（逐字节相同）；`--quiet=1` 的退出码与 `wc -c` 的 stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 `PASS huixin-learn-report --selftest (total=<基数+3> pass=<基数+3> fail=0)` 与 `PASS huixin-learn-report --version (huixin-learn-report <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1117 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b245.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/learn_report.h`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
