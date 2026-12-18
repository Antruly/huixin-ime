# 任务：b250——huixin-settings learn history --quiet：文本只输出一行汇总 depth=<n>（task-b250，Closes #1134）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-settings learn history` 默认文本先打一行 `depth=<n>`，再按回滚顺序逐条打 `#1 pattern=… target=… existed=… w=… suppress=… s_w=…` 明细。脚本只想要撤销栈深度（或确认栈空）时得自己掐第一行。本单给 `learn history` 补 `--quiet`：默认文本只输出一行汇总 `depth=<n>`，不出任何明细行；`--json` 加不加 `--quiet` 逐字节相同；`--limit N` 仍接受（quiet 只压掉明细行，不改 depth 口径）；`--quiet` 只认精确字面量、可重复、顺序不限；只读不写盘，退出码与错误信息不变。`learn` 其它子命令不加 `--quiet`。

## 已核实事实

- `origin/main` = `9ab3d5d`（b249 已合，`VERSION=0.3.115`；`./build/huixin-settings --selftest` 末行为 `total=69 pass=69 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.116`）；再跑 `./build/huixin-settings --selftest | tail -1` 现读 total，本单新增 3 条后总数 = 现读值 + 3（现为 72）。
- `tools/settings.cpp`（`origin/main`，动手前按符号名/文案 grep 复核）：
  - `int learnHistory(const std::string &root, std::size_t limit, std::ostream &out, std::ostream &err, bool json = false)` 在第 1251–1293 行：`json` 分支第 1264–1283 行（`{"depth":…,"rows":[…]}`）；文本先在第 1285 行打 `depth=<n>\n`，第 1286–1292 行逐条打 `#i pattern=… target=… existed=… w=… suppress=… s_w=…\n`。
  - `learnHistory` 现有调用点两处：第 3461 行（断言 45）与第 1965 行（`main` 的 `history` 解析块）；新参数必须有默认值 `false`。
  - `main()` 的 `history` 解析块第 1937–1968 行：默认 `limit=10`、`haveLimit=false`、`json=false`；循环只认 `--json` 与 `--limit <值>`，其余 `--` 开头走 `未知参数: <arg>\n` + `usage(std::cerr)` 退 2、stdout 零字节；`return learnHistory(root, static_cast<std::size_t>(limit), std::cout, std::cerr, json);` 在第 1965 行。
  - `usage()`：`  learn history [--limit N] [--json]（看撤销栈，只读；第 1 条是下一次 undo 的对象）\n` 在第 4941 行；说明行 `learn history --json 输出单行 JSON，含 depth、rows；\n` 在第 4956 行。
  - `selftest()` 断言总数现为 69；断言 45「learn history 只读清单与撤销栈顺序」在第 3404–3462 行，铺两条已有学习（`cs\t测试`、`wm\t我们`）后 `noteSelection` 两次，`historySize()==2`、`undoHistory(1)` 顶条 `pattern="wm"`；清理 `std::filesystem::remove_all(home, ec);` 在第 4917 行；新断言追加在它之前，作新块 `// 60.` 起；既有 69 条断言不动。
- 现有 `./build/huixin-settings learn history --quiet` 把 `--quiet` 当未知参数：退 2、stdout 零字节、stderr 首行 `未知参数: --quiet`。`learn history --limit 1 --quiet` 同样退 2。
- `scripts/check-cli-selftest.sh` 对 `huixin-settings` 只校验 `--version`、`--selftest` 末行 `total=N pass=N fail=0`、`--help`、未知参数退 2；当前末行 `total=36 pass=36 fail=0`，`check-deb.sh` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `usage()` 把第 4941 行改成 `  learn history [--limit N] [--quiet] [--json]（看撤销栈，只读；第 1 条是下一次 undo 的对象）\n`，并在第 4956 行之后相邻加一行：`learn history --quiet 文本只输出一行汇总 depth=<n>；\n`；其它行文案与顺序不动。
2. `learnHistory()` 签名末尾加 `bool quiet = false`（保留默认值，其它调用不变）。`json` 分支不动。默认文本分支：`quiet` 为真时只打一行 `depth=<n>\n`（`n` = `learner.historySize()`，与 `--json` 的 depth 一致），不打 `#i …` 明细行；`quiet` 为假时输出与现在逐字节相同；只读不写盘。
3. `history` 解析块（第 1937 行）加 `bool quiet = false;`，在 `--json` 分支后加 `else if (arg == "--quiet") { quiet = true; continue; }`——只有 `--quiet` 精确字面量认；`--quiet=1` 落入 `未知参数: ` 退 2、stdout 零字节；重复幂等；与 `--limit` 顺序不限（`--limit 1 --quiet` 与 `--quiet --limit 1` 等价）；与 `--json` 顺序不限。返回处传 `quiet`：`learnHistory(root, static_cast<std::size_t>(limit), std::cout, std::cerr, json, quiet)`。
4. `selftest()` 在现读基数上 +3 条（现为 69 → 72），新块 `// 60.` 追加在 `std::filesystem::remove_all(home, ec);` 之前：
   - 夹具：照断言 45 的写法建 `const std::string root = home + "/learn-history-quiet";`，写 `learning/weights.tsv` 两条已有学习（`cs\t测试`、`wm\t我们`，`isoNow()` 时间戳，格式同断言 45），再在 `huixin::GlobalLearner` 上 `noteSelection` 两次（`cs/测试`、`wm/我们`，`session=1`）并 `flush()`，使 `historySize()==2`；记下 `weights.tsv` 与 `undo.tsv` 的读前内容。
   - ① `learnHistory(root, 1, out, err, false, true)` 退 0、`err` 为空、输出恰一行且等于 `"depth=2\n"`、不含 `#1`/`pattern=`/`target=`；同参数不带 quiet（`learnHistory(root, 1, textOut, err)`）仍以 `depth=2\n` 开头且含 `#1 pattern=wm target=我们`；两份文件读后与读前相同。
   - ② `learnHistory(root, 1, jsonQuietOut, err, true, true)` 与 `learnHistory(root, 1, jsonOut, err, true)` 逐字节相同。
   - ③ 参数面：写一个 `invoke` lambda（照断言 58 的写法，临时替换 `std::cout`/`std::cerr` rdbuf 调 `main()`）——`invoke({"history", "--data-dir", root, "--quiet"})` 退 0、输出 `depth=2\n`、stderr 空；`invoke({"history", "--data-dir", root, "--limit", "1", "--quiet"})` 与 `invoke({"history", "--data-dir", root, "--quiet", "--limit", "1"})` 同；`invoke({"history", "--data-dir", root, "--quiet", "--quiet"})` 幂等；`invoke({"history", "--data-dir", root, "--json", "--quiet"})` 与 `invoke({"history", "--data-dir", root, "--json"})` 逐字节相同；`invoke({"history", "--data-dir", root, "--quiet=1"})` 退 2、stdout 零字节、stderr 以 `未知参数: --quiet=1\n` 开头；不带 quiet 的 `invoke({"history", "--data-dir", root, "--limit", "1"})` 仍含明细行。既有 69 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.115` → `0.3.116`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/settings.cpp`、`VERSION`、`docs/verification/b250.md` 之外的文件；不改 `--json` 输出字段；不改 `--limit` 的 0..32 校验与错误文案；不改其它子命令的文案与行为；不改 `--help` 其它行文案；不改退出码语义（除 quiet 文本路径）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b250.md` 里不写家目录点目录绝对路径（CI lint 会查），原始输出里的临时目录路径脱敏成 `<tmp>` 或 `$XDG_CONFIG_HOME`。
- 交付的 `--selftest` 里不得再出现把新增断言堆进大函数导致 GCC 13 -O3 编译爆炸的写法：新块用独立小 lambda / 局部变量，`g++-13 -O3 -c tools/settings.cpp` 不应比 origin/main 慢一倍以上。

## 交付物

- `tools/settings.cpp` 的 `learnHistory()` `quiet` 参数、`usage()` 两行、`history` 的 `--quiet` 分支与 3 条新 `--selftest` 断言（总数 = 开工现读 total + 3，现为 72）。
- `VERSION` 第三位 +1（现为 `0.3.115` → `0.3.116`）。
- `docs/verification/b250.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/settings.cpp`、`docs/verification/b250.md`）；
  - `cat VERSION` 与 `./build/huixin-settings --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-settings --selftest` 末四条 PASS 行与末行 `total=<基数+3> pass=<基数+3> fail=0`；
  - `./build/huixin-settings --help` 的完整输出（含改后的 `learn history [--limit N] [--quiet] [--json]` 行与 `learn history --quiet 文本只输出一行汇总 depth=<n>；` 行）；
  - 真 CLI 演示：空 `XDG_DATA_HOME=$(mktemp -d)` 根一次（`history`、`history --quiet`、`history --json`）；另造一份带 `learning/undo.tsv` / `weights.tsv` 两条撤销记录的数据根各一次（照断言 45 的写法用 `--data-dir` 或准备好该根后跑）：`history`、`history --quiet`、`history --quiet --quiet`、`history --limit 1 --quiet`、`history --quiet --limit 1`、`history --json` 与 `history --json --quiet`、`--quiet=1` 与不带 quiet 的 `--limit 1`，各贴原文与退出码；标出 `depth=` 与 `--json` 的 `depth` 一致、`--quiet` 输出只有一行；`--quiet=1` 贴退出码 + `wc -c` 的 stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 `PASS huixin-settings --selftest (total=<基数+3> pass=<基数+3> fail=0)` 与 `PASS huixin-settings --version (huixin-settings <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1134 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b250.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/settings.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
