# 任务：b254——huixin-settings learn prune --quiet：文本省略 D 明细行，只保留汇总与 removed=（task-b254，Closes #1147）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-settings learn prune` 文本输出先打一行汇总（`floor=…\tbelow=…\tentries=…\tkept=…`），再最多打 5 行 `D\tpattern\ttarget\tw\tlast` 明细，最后打 `removed=<n>`。脚本只要计数时得自己过滤明细行。本单给 `learn prune` 补 `--quiet`：文本省略全部 `D\t` 明细行，只保留汇总行与 `removed=<n>` 行；`--json` 加不加 `--quiet` 逐字节相同；干跑只读、`--yes` 照常删除并打印 `removed=<n>`；`--quiet` 只认精确字面量、可重复、顺序不限、不计入 `--yes`/`--floor` 的两个上限；`--quiet=1` 仍按未知参数退 2、stdout 零字节；退出码与错误信息不变。其它子命令不加 `--quiet`。

## 已核实事实

- `origin/main` = `595f2a8`（`VERSION=0.3.118`；b253 #1146 合入后为 `0.3.119`，开工 `cat VERSION` 现读后第三位 +1，应为 `0.3.119` → `0.3.120`）。
- `./build/huixin-settings --selftest` 当前末行 `total=78 pass=78 fail=0`；本单新增 3 条后总数 = 现读值 + 3（应为 81）。
- `tools/settings.cpp`（`origin/main` `595f2a8`，动手前按符号名/文案 grep 复核）：
  - `int learnPrune(const std::string &root, double floor, bool confirmed, std::ostream &out, std::ostream &err, bool json = false)` 在第 1638–1688 行，注释在 1636–1637 行。
  - `json` 分支第 1655–1673 行（`if (json) { … return kExitOk; }`），返回前不动。
  - 文本分支第 1676–1686 行：第 1676–1677 行打汇总 `floor=<%.4f>\tbelow=<n>\tentries=<n>\tkept=<n>\n`；第 1679–1683 行循环 `top = min(below.size(), 5)` 打每行 `D\t<pattern>\t<target>\t<%.4f w>\t<last>\n`；第 1684 行 `const std::size_t removed = confirmed ? learner.pruneBelow(floor) : 0;`；第 1685 行打 `removed=<n>\n`；第 1686 行 `return kExitOk;`。
  - `learnPrune` 现有调用点：断言 43（第 3335 行起，第 3350、3361、3376 行）、断言 49（第 3726 行起，第 3742、3763、3775、3789 行）、`main` 的 `prune` 块第 2064 行；新参数必须有默认值 `false`，既有调用不变。
  - `main()` 的 `prune` 解析块第 2014–2065 行：默认 `confirmed=false`、`json=false`、`floor=GlobalLearner::kSuppressFloor`、`seen=0`；循环里 `--json` 直接 `continue` 不计 `seen`；`--yes` 与 `--floor`/`--floor=` 各 `++seen`，超过 2 退 2，非法 `--floor` 打 `--floor 只认 (0, 1]: <值>\n` 退 2；其它 `--` 前缀走 `未知参数: <arg>\n` + `usage(std::cerr)` 退 2、stdout 零字节；第 2064 行 `return learnPrune(root, floor, confirmed, std::cout, std::cerr, json);`。
  - `usage()`：第 5443 行 `  learn prune [--yes] [--floor F] [--json]（默认干跑，--yes 才删）\n`；第 5464 行说明 `learn prune --json 输出单行 JSON，含 floor、below、entries、kept，rows（pattern、target、w、last）与 removed；\n`，下一行是 `learn drop 删一条并立即写盘；learn export 导出全部学习数据，\n`。
  - 断言 43 的夹具（第 3339–3387 行）：`root = home + "/learn-prune"`，两行 `pian`/`片` 0.5000 近期 与 `pian`/`便` 0.0005 四百天前，干跑输出以 `floor=0.0100\tbelow=1\tentries=2\tkept=1\n` 开头、含 `D\tpian\t便\t` 与 `removed=0\n`；`--yes` 后 `removed=1\n` 且盘上只剩 1 条。断言 62 的 `invoke` lambda 在第 5284 行起（`argvStorage` 前缀 `{"huixin-settings", "learn"}`）；`std::filesystem::remove_all(home, ec);` 在第 5413 行。
- 现有 `./build/huixin-settings learn prune --quiet` 把 `--quiet` 当未知参数：退 2、stdout 零字节、stderr 首行 `未知参数: --quiet`。
- `scripts/check-cli-selftest.sh` 当前末行 `total=36 pass=36 fail=0`，`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `usage()`（`tools/settings.cpp` 第 5443 行）把 `  learn prune [--yes] [--floor F] [--json]（默认干跑，--yes 才删）` 改成 `  learn prune [--yes] [--floor F] [--quiet] [--json]（默认干跑，--yes 才删）`；在第 5464 行 `learn prune --json …` 说明之后相邻加一行 `learn prune --quiet 文本省略 D 明细行，只保留汇总行与 removed= 行；\n`；其它行文案与顺序不动。
2. `learnPrune()` 末尾加 `bool quiet = false`（保留默认值，现有调用不变）：`json` 分支不动；文本分支在 `quiet` 为真时跳过第 1679–1683 行的 `D\t` 循环，只保留汇总行 `floor=…\tbelow=…\tentries=…\tkept=…\n` 与 `removed=<n>\n`；非 quiet 文本与现在逐字节相同；干跑不写盘，`--yes` 照常走 `pruneBelow()` 并打印 `removed=<n>`。
3. `prune` 参数解析块（第 2014 行起）加 `bool quiet = false;` 与精确字面量 `--quiet` 分支（与 `--json` 同类：`continue`、不计入 `seen`、重复幂等、与 `--yes`/`--floor`/`--json` 顺序不限；放在未知参数判定之前）；`--quiet=1` 仍按未知参数退 2、stdout 零字节、stderr 以 `未知参数: --quiet=1\n` 开头；第 2064 行返回处传 `quiet`。
4. `--selftest` 在现读基数（现为 78）上 +3 条（→ 81），新块 `// 63.` 追加在 `std::filesystem::remove_all(home, ec);`（第 5413 行）之前，既有 78 条断言全部保持 PASS：
   - ① 直接调 `learnPrune(root, 0.01, false, out, err, false, true)`（夹具照断言 43：`pian`/`片` 0.5000 近期、`pian`/`便` 0.0005 四百天前）退 0、stderr 空、输出恰为 `floor=0.0100\tbelow=1\tentries=2\tkept=1\nremoved=0\n`、不含 `D\t`；同参数不带 quiet 仍含 `D\tpian\t便\t` 与 `removed=0\n`；`weights.tsv` 读前读后相同。
   - ② `--yes` + quiet：独立夹具根（另建 `home + "/learn-prune-quiet-yes"`，同款两行）上调 `learnPrune(root2, 0.01, true, out, err, false, true)` 退 0、输出恰为 `floor=0.0100\tbelow=1\tentries=2\tkept=1\nremoved=1\n`、不含 `D\t`，盘上只剩 1 条（`pian`/`片` 在、`pian`/`便` 不在）；同根再跑一次 `below=0\tentries=1\tkept=1` 且 `removed=0\n`。
   - ③ CLI 参数面（照断言 62 的 `invoke` 写法：`argvStorage` 前缀 `{"huixin-settings", "learn"}`，临时替换 `std::cout`/`std::cerr` rdbuf 调 `main()`）：`invoke({"prune", "--data-dir", root, "--quiet"})` 退 0、stdout 只有两行（不含 `D\t`）、stderr 空；`invoke({"prune", "--data-dir", root, "--quiet", "--floor", "0.01"})` 与 `--floor 0.01 --quiet` 逐字节相同；重复 `--quiet` 幂等；`invoke({"prune", "--data-dir", root, "--json", "--quiet"})` 与不带 `--quiet` 的 `--json` 输出逐字节相同；`invoke({"prune", "--data-dir", root, "--quiet=1"})` 退 2、stdout 零字节、stderr 以 `未知参数: --quiet=1\n` 开头；`invoke({"prune", "--data-dir", root, "--yes", "--quiet"})` 与 `--quiet --yes` 等价且真删（独立夹具根，避免影响 ①）。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/settings.cpp`、`VERSION`、`docs/verification/b254.md` 之外的文件；不改 `learnPrune` 的 `json` 分支、干跑/`--yes` 行为、`--floor` 校验与错误文案。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b254.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/settings.cpp` 的 `quiet` 参数、参数解析、`usage()` 两处文案改动；`VERSION` 第三位 +1。
- `docs/verification/b254.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/settings.cpp`、`docs/verification/b254.md`）；
  - `cat VERSION` 与 `./build/huixin-settings` 帮助中 `learn prune` 相关行原文；
  - `./build/huixin-settings --selftest` 末行 `total=81 pass=81 fail=0`；
  - 用临时数据根跑 `./build/huixin-settings learn prune --data-dir <tmp> --quiet` 与不带 `--quiet` 的原始输出对比（证明省略 `D\t`、保留汇总与 `removed=0`，干跑后 `weights.tsv` sha256 不变，`--yes --quiet` 真删）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5，写明 selftest 总数与新增 3 条断言的名称。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b254.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/settings.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
