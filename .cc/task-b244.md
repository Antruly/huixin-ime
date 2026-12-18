# 任务：b244——huixin-doctor --quiet：文本与 --tsv 省略 ok 事实行（task-b244，Closes #1114）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-doctor` 人类可读与 `--tsv` 模式逐行列出全部事实行（含大量 `ok`），只想看问题项时得自己 grep。本单给 `huixin-doctor` 补 `--quiet`：文本与 `--tsv` 省略状态为 `ok` 的事实行，保留 `建议` 节与 `结论` 节（含其中的 `ok` 行）；`--json` 输出不受 `--quiet` 影响、与不带时逐字节相同；退出码仍按全部事实行计算；`--quiet` 只认精确字面量、可重复、顺序不限。

## 已核实事实

- `origin/main` = `f5f4ff0`（b243 已合，`VERSION=0.3.109`；`./build/huixin-doctor --selftest` 末行为 `total=16 pass=16 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.110`）；再跑 `./build/huixin-doctor --selftest | tail -1` 现读 total，本单新增 3 条后总数 = 现读值 + 3（现为 19）。
- `tools/doctor.h`（`origin/main`，动手前按符号名/文案 grep 复核）：
  - `struct Options` 第 57–66 行：字段 `dir` / `tsv` / `json` / `crashLog`，本单加 `bool quiet = false;`。
  - `helpText()` 第 70 行起，`--json` 说明在第 77 行、`--crash` 在第 78 行，`-h, --help` 在第 79 行。
  - `parseArgs()` 第 86 行起；`--tsv` / `--json` 分支在第 151–155 行，未知选项分支在第 156 行。
  - `writeRows(const std::vector<Row> &rows, bool tsv, std::ostream &out)` 第 649 行起：`tsv` 为真时每行输出 `状态\t节/项\t值\n`；否则先算 `itemWidth`（遍历 rows），打表头 `状态 项目 值`，再按行打并空行分节。
  - `run()` 末尾第 984–995 行：先数 `okCount/warnCount/failCount` 与 `buildAdvice(rows, root)`，插入建议行，再拼 `结论/总览` 行；第 986–990 行 `if (options.json) writeJson(...) else writeRows(rows, options.tsv, out);`，末尾按 `failCount > 0` 退 4、`warnCount > 0` 退 3、否则 0。
- `tools/doctor.cpp`：`runDoctor()` 第 82 行起；`selftest()` 第 390 行起，现有 16 条断言（`// 1.` 到 `// 15.` 及第 771 行「临时根已清理」），第 773 行 `std::filesystem::remove_all(tempRoot, cleanupEc);` 是清理，新断言 17–19 追加在 `// 15.` 块之后、`std::error_code cleanupEc;` 之前。
- 现有 `./build/huixin-doctor --quiet` 把 `--quiet` 当未知选项：退 2、stdout 零字节、stderr 含 `不认识的选项: --quiet`。
- `scripts/check-cli-selftest.sh` 对 `huixin-doctor` 只校验 `--version`、`--selftest` 末行 `total=N pass=N fail=0`、`--help`、未知参数退 2；`--quiet=1` 仍走未知选项分支。

## 要做

1. `helpText()` 加一行：`"  --quiet            人类可读与 --tsv 输出省略 ok 事实行，保留建议与结论；--json 不变\n"`（放在 `--json` 行之后、`--crash` 行之前）。
2. `Options` 加 `bool quiet = false;`；`parseArgs()` 在 `--json` 分支旁加 `else if (arg == "--quiet") { options.quiet = true; }`。只认精确字面量：`--quiet=1` 落入未知选项分支（退 2，stdout 零字节）。重复幂等、与 `--dir`/`--data-dir`/`--crash`/`--tsv`/`--json` 顺序不限。
3. 输出过滤：只在非 JSON 路径生效。在 `run()` 里 `if (options.json)` 分支保持原样、`rows` 原封不动传给 `writeJson`；`options.quiet` 为真时构造一份过滤后的副本传给 `writeRows`：丢弃 `row.status == Status::Ok` 且 `row.section != "建议"` 且 `row.section != "结论"` 的行；其余（`warn`/`fail` 事实行、全部「建议」行含 `ok` 的「建议/无」、`结论/总览` 行）按原顺序保留。`tsv` 与人类可读两种模式都走这份过滤。退出码与 `buildAdvice` 的输入仍用未过滤的完整 `rows`，`--quiet` 不改退出码。
4. `selftest()` 在现读基数上 +3 条（现为 16 → 19），编号 17–19，全部基于已有的 `emptyRoot`（该根有 warn 行，也有 ok 事实行）：
   - 17. `--quiet` 文本：`runDoctor({"--dir", emptyRoot, "--quiet"})` 与不带 `--quiet` 的退出码相同（预期 3）、stderr 均为空；带 `--quiet` 的输出包含 `结论/总览` 与 `"建议/"`，且不含任何状态列为 `ok` 的非建议/非结论事实行（按行首/对齐不敏感的方式判，例如逐行找 `ok` 状态且排除 `建议/` 与 `结论/`；同时断言不带 `--quiet` 的输出去掉 `ok` 事实行后与调用的输出行集合一致，或断言输出行数严格少于不带 `--quiet` 的输出行数）；
   - 18. `--quiet` 与 `--tsv`、`--json`：`--tsv --quiet` 每行仍是三列 `状态\t节/项\t值`，其中状态为 `ok` 的行只允许 `节/项` 以 `建议/` 或 `结论/` 开头，且输出行数严格少于不带 `--quiet` 的 `--tsv`、退出码同为 3；`--json --quiet` 的输出与不带 `--quiet` 的 `--json` 逐字节相同、退出码相同；
   - 19. 参数面：`--quiet --quiet`、`--quiet --tsv`、`--tsv --quiet` 三者输出与单次 `--quiet`（对应模式）逐字节相同；`--quiet=1 --dir <emptyRoot>` 退 2、stdout 零字节、stderr 非空；`--help` 含 `--quiet` 与 `省略 ok 事实行` 字样。
   既有 16 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.109` → `0.3.110`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/doctor.h`、`tools/doctor.cpp`、`VERSION`、`docs/verification/b244.md` 之外的文件；不改 `--json` 输出字段与 `--help` 其它行文案；不改任何检查逻辑（读盘/条数/退出码）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/doctor.h` 的 `Options.quiet`、帮助行、`parseArgs` 的 `--quiet` 分支、`run()` 里的非 JSON 过滤。
- `tools/doctor.cpp` 的 3 条新 `--selftest` 断言（总数 = 开工现读 total + 3）。
- `VERSION` 第三位 +1（现为 `0.3.109` → `0.3.110`）。
- `docs/verification/b244.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/doctor.h`、`tools/doctor.cpp`、`docs/verification/b244.md`）；
  - `cat VERSION` 与 `./build/huixin-doctor --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-doctor --selftest` 末五条 PASS 行与末行 `total=<基数+3> pass=<基数+3> fail=0`；
  - `./build/huixin-doctor --help` 的完整输出（含 `--quiet` 行）；
  - 真 CLI 演示（`mktemp -d` 造空根）：`doctor --dir <空根> --tsv` 与 `doctor --dir <空根> --tsv --quiet` 各贴原文（后者只少 `ok` 事实行）；`doctor --dir <空根>` 与 `doctor --dir <空根> --quiet` 各贴原文或行数对比；`doctor --dir <空根> --json` 与 `doctor --dir <空根> --json --quiet` 各贴 sha256（逐字节相同）与退出码；`doctor --quiet=1` 的退出码与 `wc -c` 的 stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 `PASS huixin-doctor --selftest (total=<基数+3> pass=<基数+3> fail=0)` 与 `PASS huixin-doctor --version (huixin-doctor <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1114 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b244.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/doctor.h`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
