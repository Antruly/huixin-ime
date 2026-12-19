# 任务：b252——huixin-settings learn explain --quiet：文本只保留汇总行，省略 P/S 明细（task-b252，Closes #1140）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-settings learn explain <缩写>` 文本输出先打两行汇总（`pattern=<缩写>`、`positive=<n>\tsuppress=<m>\ttruncated=<yes|no>`），再逐条打 `P\t…` / `S\t…` 明细行。脚本只要两行计数时得自己过滤明细行。本单给 `learn explain` 补 `--quiet`：只给缩写时文本省略全部 `P\t` 与 `S\t` 明细行，只保留那两行汇总；给了词时本来就只有两行汇总，`--quiet` 与不带逐字节相同；`--json` 加不加 `--quiet` 逐字节相同；`--quiet` 只认精确字面量、可重复、顺序不限；只读不写盘，退出码与错误信息不变（查不到仍退 4）。其它子命令不加 `--quiet`。

## 已核实事实

- `origin/main` = `ac0435c`（b251 已合，`VERSION=0.3.117`；`./build/huixin-settings --selftest` 末行为 `total=75 pass=75 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.118`）；再跑 `./build/huixin-settings --selftest | tail -1` 现读 total，本单新增 3 条后总数 = 现读值 + 3（现为 78）。
- `tools/settings.cpp`（`origin/main`，动手前按符号名/文案 grep 复核）：
  - `int learnExplain(const std::string &root, const std::string &pattern, const std::string &target, std::ostream &out, std::ostream &err, bool json = false)` 在第 1053–1055 行。
  - 只给缩写的文本分支在 1123–1141 行：第 1123–1127 行依次打 `pattern=<pattern>\n` 与 `positive=<n>\tsuppress=<m>\ttruncated=<yes|no>\n`，第 1129–1134 行打每行 `P\ttarget\tw\tnEff\tsessions\tfirst\tlast\tsource\n`，第 1135–1139 行打每行 `S\ttarget\tw\tfirst\tlast\n`；第 1140–1141 行 `return positives.empty() && suppressions.empty() ? kExitNotFound : kExitOk;`。`json` 分支在前面（1081–1121 行）返回，不动。
  - 给了词的文本分支在 1173–1180 行：只有两行 `pattern=<pattern>\ttarget=<target>\n` 与 `positive=<0|1>\tw=…\tnEff=…\tsessions=…\tfirst=…\tlast=…\tsource=…\n`，以及 `suppress=…\tvisible=…\n`，没有明细行；第 1181–1183 行在 `!record && suppress <= 0.0` 时返回 `kExitNotFound`。
  - `learnExplain` 现有调用点：断言 41（第 3187 行起，第 3209、3236、3251 行直接调用）、`main` 的 `explain` 解析块第 2131–2132 行；新参数必须有默认值 `false`，既有调用不变。
  - `main()` 的 `explain` 解析块第 2109–2134 行：现在只认 `--json`，其它 `--` 前缀走 `未知参数: <arg>\n` + `usage(std::cerr)` 退 2、stdout 零字节；位置参数 1–2 个（缩写、可选词），0 个或超过 2 个退 2。
  - `usage()`：第 5307 行 `  learn explain <缩写> [<词>] [--json]（查不到时退出码 4）\n`；第 5319–5320 行说明 `learn explain 按串摊开正向与抑制两张表，给了词就只看这一对；\n` 与 `learn explain --json 输出单行 JSON，含 positive、pos、sup 或 target、visible；\n`。
  - `selftest()` 断言总数现为 75；断言 41「learn explain 摊开两张表、给词下钻、查不到返回 4、全程不写盘」在第 3187 行起（夹具 `home + "/learn-explain"`，`pian` 正向 `便` 0.5000 / `片` 0.1200 与抑制 `片` 0.3000，`chang` 正向 `肠` 0.1300；不给词输出 5 行：两行汇总 + 2 条 `P\t` + 1 条 `S\t`）；断言 60 的 `invoke` lambda 在第 5005 行附近（`argvStorage` 前缀 `{"huixin-settings", "learn"}`，临时替换 `std::cout`/`std::cerr` rdbuf 调 `main()`）；`std::filesystem::remove_all(home, ec);` 在第 5278 行；新断言追加在它之前，作新块 `// 62.` 起；既有 75 条断言不动。
- 现有 `./build/huixin-settings learn explain pian --quiet` 把 `--quiet` 当未知参数：退 2、stdout 零字节、stderr 首行 `未知参数: --quiet`。
- `scripts/check-cli-selftest.sh` 当前末行 `total=36 pass=36 fail=0`，`check-deb.sh` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `usage()` 把第 5307 行改成 `  learn explain <缩写> [<词>] [--quiet] [--json]（查不到时退出码 4）\n`，并在第 5320 行之后相邻加一行：`learn explain --quiet 文本只输出汇总行（pattern、positive），省略 P/S 明细行；\n`；其它行文案与顺序不动。
2. `learnExplain()` 签名末尾加 `bool quiet = false`（保留默认值，其它调用不变）。`json` 分支不动。只给缩写的文本分支：`quiet` 为真时第 1123–1127 行两行汇总照打，跳过第 1129–1139 行的 `P\t`/`S\t` 明细循环，第 1140–1141 行退出码口径不变（正抑皆空仍退 4）；`quiet` 为假时输出与现在逐字节相同。给了词的文本分支不受 `quiet` 影响（输出逐字节相同）。全程只读不写盘。
3. `explain` 解析块（第 2109 行）加 `bool quiet = false;`，在 `--json` 分支后、`arg.rfind("--", 0) == 0` 判定之前加 `if (arg == "--quiet") { quiet = true; continue; }`——只有 `--quiet` 精确字面量认；`--quiet=1` 落入 `未知参数: ` 退 2、stdout 零字节；重复幂等；与位置参数、`--json` 顺序不限。返回处传 `quiet`：`learnExplain(root, positional[0], target, std::cout, std::cerr, json, quiet)`。
4. `selftest()` 在现读基数上 +3 条（现为 75 → 78），新块 `// 62.` 追加在 `std::filesystem::remove_all(home, ec);`（第 5278 行）之前：
   - 夹具：照断言 41 造 `const std::string root = home + "/learn-explain-quiet";`，写同样的 4 条 `learning/weights.tsv`（`pian` 正向 `便` 0.5000、`片` 0.1200，`pian` 抑制 `片` 0.3000，`chang` 正向 `肠` 0.1300）；记下 `weights.tsv` 读前内容。
   - ① `learnExplain(root, "pian", "", out, err, false, true)` 退 0、`err` 为空、输出恰为 `"pattern=pian\npositive=2\tsuppress=1\ttruncated=no\n"`、不含 `P\t` 与 `S\t`；同参数不带 quiet（`learnExplain(root, "pian", "", textOut, err)`）仍含 `P\t` 行与 `S\t` 行；只读，`weights.tsv` 读后与读前相同。
   - ② 给词模式：`learnExplain(root, "pian", "片", tqOut, err, false, true)` 与 `learnExplain(root, "pian", "片", tOut, err)` 逐字节相同且退 0；查不到的词 `learnExplain(root, "pian", "没有", missOut, err, false, true)` 退 4；查不到的串 `learnExplain(root, "zzz", "", noneOut, err, false, true)` 退 4 且输出恰为 `"pattern=zzz\npositive=0\tsuppress=0\ttruncated=no\n"`。
   - ③ 参数面：写一个 `invoke` lambda（照断言 60 的写法：`argvStorage` 前缀 `{"huixin-settings", "learn"}`，临时替换 `std::cout`/`std::cerr` rdbuf 调 `main()`）——`invoke({"explain", "--data-dir", root, "pian", "--quiet"})` 退 0、输出恰为 `"pattern=pian\npositive=2\tsuppress=1\ttruncated=no\n"`、stderr 空；`invoke({"explain", "--data-dir", root, "--quiet", "pian"})` 相同；`invoke({"explain", "--data-dir", root, "pian", "--quiet", "--quiet"})` 幂等；`invoke({"explain", "--data-dir", root, "pian", "--json", "--quiet"})` 与 `invoke({"explain", "--data-dir", root, "pian", "--json"})` 逐字节相同；`invoke({"explain", "--data-dir", root, "pian", "--quiet=1"})` 退 2、stdout 零字节、stderr 以 `未知参数: --quiet=1\n` 开头；`invoke({"explain", "--data-dir", root, "pian", "片", "--quiet"})` 与不带 quiet 的给词 CLI 输出逐字节相同；不带 quiet 的 `invoke({"explain", "--data-dir", root, "pian"})` 仍含 `P\t便`。既有 75 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.117` → `0.3.118`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/settings.cpp`、`VERSION`、`docs/verification/b252.md` 之外的文件；不改 `--json` 输出字段；不改位置参数个数校验与错误文案；不改其它子命令的文案与行为；不改 `--help` 其它行文案；不改退出码语义（除 quiet 文本路径）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b252.md` 里不写家目录点目录绝对路径（CI lint 会查），原始输出里的临时目录路径脱敏成 `<tmp>` 或 `$XDG_CONFIG_HOME`。
- 交付的 `--selftest` 里不得再出现把新增断言堆进大函数导致 GCC 13 -O3 编译爆炸的写法：新块用独立小 lambda / 局部变量，`g++-13 -O3 -c tools/settings.cpp` 不应比 origin/main 慢一倍以上。

## 交付物

- `tools/settings.cpp` 的 `learnExplain()` `quiet` 参数、`usage()` 两行、`explain` 的 `--quiet` 分支与 3 条新 `--selftest` 断言（总数 = 开工现读 total + 3，现为 78）。
- `VERSION` 第三位 +1（现为 `0.3.117` → `0.3.118`）。
- `docs/verification/b252.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/settings.cpp`、`docs/verification/b252.md`）；
  - `cat VERSION` 与 `./build/huixin-settings --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-settings --selftest` 末四条 PASS 行与末行 `total=<基数+3> pass=<基数+3> fail=0`；
  - `./build/huixin-settings --help` 的完整输出（含改后的 `learn explain <缩写> [<词>] [--quiet] [--json]（查不到时退出码 4）` 行与 `learn explain --quiet 文本只输出汇总行（pattern、positive），省略 P/S 明细行；` 行）；
  - 真 CLI 演示：造一份含 `learning/weights.tsv`（同断言 41 的 4 行）的数据根，跑 `explain pian`、`explain pian --quiet`、`explain --quiet pian`、`explain pian --quiet --quiet`、`explain pian 片`、`explain pian 片 --quiet`、`explain pian --json` 与 `explain pian --json --quiet`、`explain pian --quiet=1`、`explain zzz --quiet`、`explain`（缺缩写），各贴原文与退出码；标出 `explain pian --quiet` 输出恰 2 行（`pattern=pian` 与 `positive=2\tsuppress=1\ttruncated=no`、无 `P\t`/`S\t`），`--quiet=1` 的 stdout `wc -c` 为 0，`explain zzz --quiet` 退出码 4 且仍打两行汇总；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 `PASS huixin-settings --selftest (total=<基数+3> pass=<基数+3> fail=0)` 与 `PASS huixin-settings --version (huixin-settings <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1140 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b252.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/settings.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
