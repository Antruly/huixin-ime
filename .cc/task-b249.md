# 任务：b249——huixin-settings list --quiet：文本只输出一行汇总（task-b249，Closes #1129）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-settings list` 默认文本模式打一行表头 `名称<TAB>当前值<TAB>默认值<TAB>说明` 加每个配置项一行，脚本只想要条数（或确认读得到配置）时得自己数行。本单给顶层 `list` 补 `--quiet`：默认文本只输出一行汇总 `entries=<n>`，不出表头与条目行；`--json` 加不加 `--quiet` 逐字节相同；`--quiet` 只认精确字面量、可重复、顺序不限；只读不写盘，退出码与错误信息不变。`get` / `set` 不加 `--quiet`。

## 已核实事实

- `origin/main` = `d4162f6`（b248 已合，`VERSION=0.3.114`；`./build/huixin-settings --selftest` 末行为 `total=66 pass=66 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.115`）；再跑 `./build/huixin-settings --selftest | tail -1` 现读 total，本单新增 3 条后总数 = 现读值 + 3（现为 69）。
- `tools/settings.cpp`（`origin/main`，动手前按符号名/文案 grep 复核）：
  - `int listConfig(const std::string &path, std::ostream &out, bool json = false)` 第 93–94 行。`json` 分支（第 101 行起）打单行 `{"entries":<keys.size()>,"rows":[...]}`；文本分支在第 131–139 行：先打 `名称\t当前值\t默认值\t说明\n`，再对 `huixin_cli::configKeys()` 每项打 `key\tcurrent\tdefault\ttip\n`。
  - `main()` 的顶层解析块第 5037–5072 行：`if (command == "list" || command == "get" || command == "set")`，循环只认 `--json`，其余 `--` 开头打 `未知参数: <arg>\n` + `usage(std::cerr)` 退 2、stdout 零字节；`return listConfig(path, std::cout, json);` 在第 5066 行。`get`/`set` 的返回在第 5069–5072 行。
  - `usage()`：`  list [--json]\n` 在第 4813 行；说明行 `list --json 输出单行 JSON，含 entries、rows（key、value、default、tip）；\n` 在第 4867 行。
  - `selftest()` 断言 54「list/get/set --json …」在第 4168 行（其中 `listConfig(conf, listTextOut)` 在不存在的 `dir/huixin.conf` 上跑，得默认值、文本首行是表头）；断言 58（`phrase list --quiet`）在第 4673 行、末块结束在第 4802 行，清理 `std::filesystem::remove_all(home, ec);` 在第 4804 行；新断言追加在它之前，作新块 `// 59.` 起；既有 66 条断言不动。
  - 现有 `listConfig(...)` 调用（第 2333、2435、4177、4202 行与第 5066 行）都是 2 参或 3 参，新参数必须有默认值 `false`。
- 现有 `./build/huixin-settings list --quiet` 把 `--quiet` 当未知参数：退 2、stdout 零字节、stderr 首行 `未知参数: --quiet`。`./build/huixin-settings get PageSize --quiet` 同样退 2。
- `scripts/check-cli-selftest.sh` 对 `huixin-settings` 只校验 `--version`、`--selftest` 末行 `total=N pass=N fail=0`、`--help`、未知参数退 2；当前末行 `total=36 pass=36 fail=0`，`check-deb.sh` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `usage()` 把第 4813 行改成 `  list [--quiet] [--json]\n`，并在第 4867 行之后相邻加一行：`list --quiet 文本只输出一行汇总 entries=<n>；\n`；其它行文案与顺序不动。
2. `listConfig()` 签名末尾加 `bool quiet = false`（保留默认值，其它调用不变）。`json` 分支不动。默认文本分支：`quiet` 为真时不打表头与条目行，只打一行 `entries=<n>\n`（`n` = `huixin_cli::configKeys().size()`，与 `--json` 的 entries 一致）；缺配置文件时仍按默认值算条数；只读不写盘。
3. 顶层解析块（第 5037 行）加 `bool quiet = false;`，在 `--json` 分支后加 `else if (command == "list" && arg == "--quiet") { quiet = true; continue; }`——只有 `list` 认 `--quiet`，`get`/`set` 给 `--quiet` 仍落入 `未知参数: ` 退 2、stdout 零字节。`--quiet` 只认精确字面量：`--quiet=1` 退 2；重复幂等；与 `--json` 顺序不限；`list` 的位置参数个数仍须为 0。返回处传 `quiet`：`listConfig(path, std::cout, json, quiet)`。
4. `selftest()` 在现读基数上 +3 条（现为 66 → 69），新块 `// 59.` 追加在 `std::filesystem::remove_all(home, ec);` 之前：
   - 夹具：新建 `const std::string dir = home + "/list-quiet";` 并 `create_directories`，`conf = dir + "/huixin.conf"`（不存在，走默认值；照断言 54 的写法）。`const auto keys = huixin_cli::configKeys();`
   - ① `listConfig(conf, out, false, true)` 退 0、输出恰一行且等于 `"entries=" + std::to_string(keys.size()) + "\n"`，不含 `名称\t` 与 `\t`；同文件不带 quiet 的文本输出仍以 `名称\t当前值\t默认值\t说明\n` 开头、行数 = `keys.size() + 1`；文件字节读前读后相同（不存在仍不存在）。
   - ② `listConfig(conf, jsonQuietOut, true, true)` 与 `listConfig(conf, jsonOut, true)` 逐字节相同。
   - ③ 参数面：写一个 `invoke` lambda（`{"huixin-settings", tokens...}` 直接调 `main()`，照其它块临时替换 `std::cout`/`std::cerr` rdbuf 的写法）——`invoke({"list", "--quiet"})` 与 `invoke({"list", "--quiet", "--quiet"})` 都退 0、输出 `entries=<keys.size()>\n`；`invoke({"list", "--json", "--quiet"})` 与 `invoke({"list", "--json"})` 逐字节相同；`invoke({"list", "--quiet=1"})` 退 2、stdout 零字节、stderr 以 `未知参数: --quiet=1\n` 开头；`invoke({"get", "PageSize", "--quiet"})` 退 2、stdout 零字节、stderr 以 `未知参数: --quiet\n` 开头。
   既有 66 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.114` → `0.3.115`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/settings.cpp`、`VERSION`、`docs/verification/b249.md` 之外的文件；不改 `--json` 输出字段；不改 `get`/`set`/`reload`/`migrate`/`phrase *`/`learn *` 的文案与行为；不改 `--help` 其它行文案；不改退出码语义（除 quiet 文本路径）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b249.md` 里不写家目录点目录绝对路径（CI lint 会查），原始输出里的临时目录路径脱敏成 `<tmp>` 或 `$XDG_CONFIG_HOME`。
- 交付的 `--selftest` 里不得再出现本节这种把新增断言堆进大函数导致 GCC 13 -O3 编译爆炸的写法：新块用独立小 lambda / 局部变量，`g++-13 -O3 -c tools/settings.cpp` 不应比 origin/main 慢一倍以上。

## 交付物

- `tools/settings.cpp` 的 `listConfig()` `quiet` 参数、`usage()` 两行、`list` 的 `--quiet` 分支与 3 条新 `--selftest` 断言（总数 = 开工现读 total + 3）。
- `VERSION` 第三位 +1（现为 `0.3.114` → `0.3.115`）。
- `docs/verification/b249.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/settings.cpp`、`docs/verification/b249.md`）；
  - `cat VERSION` 与 `./build/huixin-settings --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-settings --selftest` 末四条 PASS 行与末行 `total=<基数+3> pass=<基数+3> fail=0`；
  - `./build/huixin-settings --help` 的完整输出（含改后的 `list [--quiet] [--json]` 行与 `list --quiet 文本只输出一行汇总 entries=<n>；` 行）；
  - 真 CLI 演示（`XDG_CONFIG_HOME=$(mktemp -d)` 空根 + 另造一份带 `PageSize=7` 的根各一次）：`list`、`list --quiet`、`list --quiet --quiet`、`list --quiet --json` 与 `list --json` 各贴原文与退出码，标出 `entries=<n>` 的 n 与 `--json` 的 entries 一致、`list --quiet` 只有一行；`--quiet=1` 与 `get PageSize --quiet` 的退出码 + `wc -c` 的 stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 `PASS huixin-settings --selftest (total=<基数+3> pass=<基数+3> fail=0)` 与 `PASS huixin-settings --version (huixin-settings <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1129 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b249.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/settings.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
