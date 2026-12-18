# 任务：b247——huixin-settings learn stats --quiet：文本只输出一行汇总（task-b247，Closes #1123）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-settings learn stats` 默认文本模式打 `path=` 行、计数行 `entries=… max=… suppress=… bad=…`、独立 `patterns=` 行，再跟最多 5 条 `top` 行；脚本只要计数（尤其串数 patterns）时得自己逐行解析。本单给 `learn stats` 补 `--quiet`：默认文本只输出一行汇总 `entries=<n> max=<m> suppress=<s> bad=<b> patterns=<p>`，不出 `path=` 行、独立 `patterns=` 行与 `top` 行；`--json` 加不加 `--quiet` 逐字节相同；`--quiet` 只认精确字面量、可重复、顺序不限，与 `--data-dir` / `--json` 任意组合；只读不写盘，退出码与错误信息不变。

## 已核实事实

- `origin/main` = `97f3dcc`（b246 已合，`VERSION=0.3.112`；`./build/huixin-settings --selftest` 末行为 `total=60 pass=60 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.113`）；再跑 `./build/huixin-settings --selftest | tail -1` 现读 total，本单新增 3 条后总数 = 现读值 + 3（现为 63）。
- `tools/settings.cpp`（`origin/main`，动手前按符号名/文案 grep 复核）：
  - `int learnStats(const std::string &root, std::ostream &out, std::ostream &err, bool json = false)` 第 1665–1666 行。函数体：`learner.enabled()` 不对退 1 打 `学习数据打不开: `；`positives = learner.listEntries()`、`suppressions = learner.listSuppressions()`；按 `pattern` 分组算 `count` 与最高 `best`，按 `count` 降序、`pattern` 升序排 `ranked`；`json` 分支在 `if (json)`（约第 1713 行）打单行 JSON（`path`/`entries`/`max`/`suppress`/`bad`/`patterns`/`top`）；文本分支在第 1736–1750 行：先打 `path=<绝对路径>\n`，再打 `entries=<n>\tmax=<m>\tsuppress=<s>\tbad=<b>\n`，再打 `patterns=<p>\n`，最后循环 `top` 最多 5 行 `top\t<pattern>\t<count>\t<best>\n`。
  - `usage()`：`  learn stats [--json]（只读总览）\n` 在第 4550 行；说明第 4565 行 `learn stats 给总条数、串数与前 5 个串，只读不写盘；`、第 4566 行 `learn stats --json 输出单行 JSON，含 path、entries、max、suppress、bad、patterns、top；`。
  - `learn stats` 参数解析在 `if (command == "stats")` 分支（第 1815–1827 行）：只认 `--json`，其余打 `未知参数: ` 并 `usage(std::cerr)` 退 2、stdout 零字节；返回 `learnStats(root, std::cout, std::cerr, json)`（第 1827 行）。
  - `selftest()`：断言 42「learn stats 总览与只读」在第 3222–3282 行；夹具根 `home + "/learn-stats"` 共 6 条正向 + 1 条抑制（`pian` 3 条、`chang` 2 条、`guo` 1 正 1 抑），期望计数 `entries=6\tmax=2000\tsuppress=1\tbad=0`、`patterns=3`、top 三行 `pian 3 0.5000` / `chang 2 0.4800` / `guo 1 0.0100`；空根 `home + "/learn-stats-empty"` 期望 `patterns=0` 且无 `top\t`。清理 `std::filesystem::remove_all(home, ec);` 在第 4529 行。新断言追加在清理之前（作新块 `// 57.` 起），既有 60 条断言不动。
  - 现有 `learnStats(...)` 全部按 4 参调用（第 3250、3272 行等），新参数必须有默认值 `false`。
  - selftest 里已有 `invoke({...})` 子进程辅助（用于带 `--data-dir` / `--json` 的 CLI 断言，约第 3438 行起），第 ③ 条参数面复用它。
- 现有 `./build/huixin-settings learn stats --quiet` 把 `--quiet` 当未知参数：退 2、stdout 零字节、stderr 含 `未知参数: --quiet`。
- 空数据根 `learn stats` 文本实测为 `path=…`、`entries=0\tmax=2000\tsuppress=0\tbad=0`、`patterns=0` 三行，无 `top` 行；`max=2000` 来自 `config.maxEntries` 缺省值。
- `scripts/check-cli-selftest.sh` 对 `huixin-settings` 只校验 `--version`、`--selftest` 末行 `total=N pass=N fail=0`、`--help`、未知参数退 2；当前末行 `total=36 pass=36 fail=0`，`check-deb.sh` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `usage()` 把第 4550 行改成 `  learn stats [--quiet] [--json]（只读总览）\n`，并在第 4566 行之后相邻加一行：`learn stats --quiet 文本只输出一行汇总 entries=… max=… suppress=… bad=… patterns=…；\n`；其它行文案与顺序不动。
2. `learnStats()` 签名末尾加 `bool quiet = false`（保留默认值，其它 4 参调用不变）。默认文本分支：`quiet` 为真时不打 `path=` 行、不打独立 `patterns=` 行、不打 `top` 循环，只打一行：
   `entries=<positives.size()> max=<config.maxEntries> suppress=<suppressions.size()> bad=<learner.badLineCount()> patterns=<ranked.size()>\n`
   ——五项用单个空格分隔；数值与不带 `--quiet` 的计数行/`patterns=` 行一致；空表输出恰为 `entries=0 max=2000 suppress=0 bad=0 patterns=0\n`。`json` 分支保持原样（`--quiet` 对 `--json` 无影响）；`learner.enabled()` 失败退 1 与错误信息不变；只读不写盘。
3. `stats` 分支（第 1815 行）加 `bool quiet = false;`，解析里在 `--json` 分支后加 `else if (arg == "--quiet") { quiet = true; continue; }`（只认精确字面量：`--quiet=1` 落入 `未知参数: ` 退 2、stdout 零字节；重复幂等、与 `--json` / `--data-dir` 顺序不限；不参与互斥检查）。返回处传 `quiet`：`learnStats(root, std::cout, std::cerr, json, quiet)`。
4. `selftest()` 在现读基数上 +3 条（现为 60 → 63），新块追加在 `std::filesystem::remove_all(home, ec);` 之前，全部复用已有夹具根 `home + "/learn-stats"` 与 `home + "/learn-stats-empty"`：
   - ① `learnStats(root, out, err, false, true)` 退 0、`err` 空、`out.str() == "entries=6 max=2000 suppress=1 bad=0 patterns=3\n"`，恰一行、不含 `path=` 与 `top\t`；同根不带 `quiet` 的原输出仍为 6 行且值一致；
   - ② 空表根 `learnStats(emptyRoot, out, err, false, true)` 退 0、`out.str() == "entries=0 max=2000 suppress=0 bad=0 patterns=0\n"`；
   - ③ 参数面：`invoke({"stats", "--data-dir", root, "--quiet"})` 与 `invoke({"stats", "--quiet", "--data-dir", root})` 输出相同且等于 ①；`--quiet --quiet` 幂等；`--json --quiet` 与 `--json` 逐字节相同（`learnStats` 直调与 CLI 各验证）；`--quiet=1` 退 2、stdout 零字节；空根 `--quiet` 等于 ②。
   既有 60 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.112` → `0.3.113`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/settings.cpp`、`VERSION`、`docs/verification/b247.md` 之外的文件；不改 `--json` 输出字段、其它子命令（`list` / `doctor` / `prune` / `phrase` / `learn list` 等）的文案与行为；不改 `--help` 其它行文案；不改退出码语义（除 quiet 文本路径）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/settings.cpp` 的 `learnStats()` `quiet` 参数、`usage()` 两行、`learn stats` 的 `--quiet` 分支与 3 条新 `--selftest` 断言（总数 = 开工现读 total + 3）。
- `VERSION` 第三位 +1（现为 `0.3.112` → `0.3.113`）。
- `docs/verification/b247.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/settings.cpp`、`docs/verification/b247.md`）；
  - `cat VERSION` 与 `./build/huixin-settings --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-settings --selftest` 末五条 PASS 行与末行 `total=<基数+3> pass=<基数+3> fail=0`；
  - `./build/huixin-settings --help` 的完整输出（含改后的 `learn stats [--quiet] [--json]（只读总览）` 行与 `learn stats --quiet 文本只输出一行汇总 ...；` 行）；
  - 真 CLI 演示（`mktemp -d` 造 `home` 下 `learning/weights.tsv` 6 条正向 + 1 条抑制，与夹具同形：`pian` 便 0.5000 / 片 0.2000 / 篇 0.1000、`chang` 长 0.4800 / 厂 0.0700、`guo` 过 0.0100、抑制 `guo` 国 0.3000）：同名 `learn stats --data-dir <根>`、`... --quiet`、`... --quiet --quiet`、`... --quiet --json` 与 `... --json` 各贴原文与退出码；`--quiet=1` 的退出码与 `wc -c` 的 stdout 零字节；空根 `... --quiet` 输出 `entries=0 max=2000 suppress=0 bad=0 patterns=0`；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 `PASS huixin-settings --selftest (total=<基数+3> pass=<基数+3> fail=0)` 与 `PASS huixin-settings --version (huixin-settings <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1123 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b247.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/settings.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
