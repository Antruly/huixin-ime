# 任务：b246——huixin-settings learn list --quiet：文本只输出汇总行 total=<n>（task-b246，Closes #1120）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-settings learn list` 默认文本模式每条学习记录一行，末尾两行 `source=<来源>` 与 `total=<n>`；脚本只要总数时得自己 `tail -1` 或数行。本单给 `learn list` 补 `--quiet`：默认文本只输出末行 `total=<n>`，不出条目行与 `source=` 行；`--json` 加不加 `--quiet` 逐字节相同；`--quiet` 只认精确字面量、可重复、顺序不限，与 `--data-dir` / `--limit` / `--json` 任意组合，`--limit` 不影响 total 口径（与不带 `--quiet` 末行一致）。

## 已核实事实

- `origin/main` = `86ed490`（b245 任务单已合，`VERSION=0.3.110`；`./build/huixin-settings --selftest` 末行为 `total=57 pass=57 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.111`）；再跑 `./build/huixin-settings --selftest | tail -1` 现读 total，本单新增 3 条后总数 = 现读值 + 3（现为 60）。
- `tools/settings.cpp`（`origin/main`，动手前按符号名/文案 grep 复核）：
  - `int learnList(const std::string &root, long limit, std::ostream &out, std::ostream &err, bool json = false)` 第 979–980 行；函数体：`learner.enabled()` 不对退 1 打 `学习数据打不开: `，`rows = learner.listEntries()`，`json` 分支打单行 JSON（`entries`/`source`/`total`，含 `limit` 截断），文本分支逐行打 `pattern\ttarget\tw\tnEff\tsessions\tsource`，最后打 `source=<loadSource()>\n` 与 `total=<rows.size()>\n`（第 1014–1027 行附近）。
  - `usage()` 第 4483 行起：`learn list [--limit N] [--json]` 在第 4484 行；说明第 4497 行 `learn list 只读数据根下的 learning/weights.tsv，不改盘；`、第 4498 行 `learn list --json 输出单行 JSON，含 entries、source、total；`。
  - `learn list` 参数解析在 `if (command == "list")` 分支（第 1825 行起）：只认 `--json`、`--limit N`、`--limit=N`，其余打 `未知参数: ` 并 `usage(std::cerr)` 退 2；返回 `learnList(root, limit, std::cout, std::cerr, json)`（第 1859 行）。
  - `selftest()` 第 2215 行起；断言 17「learn list 空表」在第 2547 行、断言 18「learn list 按 w 降序」在第 2558 行，夹具根分别是 `home + "/learn-empty"` 与 `home + "/learn-two"`（后者两条：`ni\t你` 0.3000、`jian\t见` 0.0800，`source=main`、`total=2`）。新断言 19–21 追加在现 `// 18.` 块之后，既有 57 条不动。
  - 其它 `learnList(...)` 调用（第 2591、2697、2761、2791、3094、3149、3181、3200 行）都按 5 参调用，新参数必须有默认值 `false`。
- 现有 `./build/huixin-settings learn list --quiet` 把 `--quiet` 当未知参数：退 2、stdout 零字节、stderr 含 `未知参数: --quiet`。
- 本机默认数据根实测 `./build/huixin-settings learn list` 末两行 `source=main`、`total=1998`；`--limit 1` 只打一行明细，末两行仍是 `source=main`、`total=1998`。
- `scripts/check-cli-selftest.sh` 对 `huixin-settings` 只校验 `--version`、`--selftest` 末行 `total=N pass=N fail=0`、`--help`、未知参数退 2；当前末行 `total=36 pass=36 fail=0`，`check-deb.sh` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `usage()` 把第 4484 行改成 `  learn list [--limit N] [--quiet] [--json]\n`，并在第 4498 行之后相邻加一行：`learn list --quiet 文本只输出汇总行 total=<n>；\n`；其它行文案与顺序不动。
2. `learnList()` 签名加 `bool quiet = false`（放最后，保留默认值，其它 5 参调用不变）。默认文本分支：若 `quiet` 为真，跳过条目循环与 `source=` 行，只打 `total=<rows.size()>` 换行；`rows` 仍按 `listEntries()` 全量取，`--limit` 不影响这一行。`json` 分支保持原样（`--quiet` 对 `--json` 无影响）；`learner.enabled()` 失败退 1 与错误信息不变；只读不写盘。
3. `learn list` 分支加 `bool quiet = false;`，解析里加 `else if (arg == "--quiet") { quiet = true; continue; }`（只认精确字面量：`--quiet=1` 落入 `未知参数: ` 退 2、stdout 零字节；重复幂等、与 `--limit` / `--json` 顺序不限；不参与互斥检查）。返回处传 `quiet`。
4. `selftest()` 在现读基数上 +3 条（现为 57 → 60），编号 19–21，全部复用已有夹具根：
   - 19. `learn-two` 的 `learnList(root, -1, out, err, false, true)` 退 0、`err` 空、`out.str() == "total=2\n"`，且等于不带 `--quiet` 文本输出的末行、不含 `source=`；
   - 20. 空表根 `learn-empty` 的 `quiet` 输出恰为 `total=0\n`、退 0；
   - 21. 参数面：`learnList(root, 1, out, err, false, true)` 输出恰为 `total=2\n`（`--limit` 只裁明细）；`learnList(root, -1, j1, err, true)` 与 `learnList(root, -1, j2, err, true, true)` 输出逐字节相同；不带 `--quiet` 的 `learnList(root, -1, ...)` 仍以 `source=main\ntotal=2\n` 结尾。
   既有 57 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.110` → `0.3.111`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/settings.cpp`、`VERSION`、`docs/verification/b246.md` 之外的文件；不改 `--json` 输出字段、其它子命令（`stats` / `doctor` / `prune` / `phrase` / `list`）的文案与行为；不改 `--help` 其它行文案；不改 `--limit` / 退出码语义（除 quiet 文本路径）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/settings.cpp` 的 `learnList()` `quiet` 参数、`usage()` 两行、`learn list` 的 `--quiet` 分支与 3 条新 `--selftest` 断言（总数 = 开工现读 total + 3）。
- `VERSION` 第三位 +1（现为 `0.3.110` → `0.3.111`）。
- `docs/verification/b246.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/settings.cpp`、`docs/verification/b246.md`）；
  - `cat VERSION` 与 `./build/huixin-settings --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-settings --selftest` 末五条 PASS 行与末行 `total=<基数+3> pass=<基数+3> fail=0`；
  - `./build/huixin-settings --help` 的完整输出（含改后的 `learn list [--limit N] [--quiet] [--json]` 行与 `learn list --quiet 文本只输出汇总行 total=<n>；` 行）；
  - 真 CLI 演示（`mktemp -d` 造 2 条学习数据根：`ni\t你` 0.3000 与 `jian\t见` 0.0800）：同名 `learn list --data-dir <根>`、`... --quiet`、`... --quiet --limit 1`、`... --quiet --json` 与 `... --json` 各贴原文与退出码；`--quiet=1` 的退出码与 `wc -c` 的 stdout 零字节；空根 `... --quiet` 输出 `total=0`；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 `PASS huixin-settings --selftest (total=<基数+3> pass=<基数+3> fail=0)` 与 `PASS huixin-settings --version (huixin-settings <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1120 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b246.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/settings.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
