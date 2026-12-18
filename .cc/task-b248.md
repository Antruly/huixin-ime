# 任务：b248——huixin-settings phrase list --quiet：文本只输出一行汇总（task-b248，Closes #1126）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-settings phrase list` 默认文本模式每条短语打一行 `缩写<TAB>内容`，短语表里还可能有注释行与坏行，脚本只要条数时得自己逐行解析（`wc -l` 会把注释/坏行算进去）。本单给 `phrase list` 补 `--quiet`：默认文本只输出一行汇总 `entries=<n>`，不出条目行；`--json` 加不加 `--quiet` 逐字节相同；`--quiet` 只认精确字面量、可重复、顺序不限，与 `--path` / `--json` 任意组合；只读不写盘，退出码与错误信息不变。

## 已核实事实

- `origin/main` = `4e619bd`（b247 已合，`VERSION=0.3.113`；`./build/huixin-settings --selftest` 末行为 `total=63 pass=63 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.114`）；再跑 `./build/huixin-settings --selftest | tail -1` 现读 total，本单新增 3 条后总数 = 现读值 + 3（现为 66）。
- `tools/settings.cpp`（`origin/main`，动手前按符号名/文案 grep 复核）：
  - `int phraseList(const std::string &path, std::ostream &out, std::ostream &err, bool json = false)` 第 447–448 行。`json` 分支在 `if (json)`（第 455 行）打单行 JSON（`entries`/`rows`）；文本分支在第 478–484 行循环 `parsePhraseLine`，命中打 `key << '\t' << text << '\n'`。
  - `runPhrase()` 第 4739 行；`phrase list` 参数解析在 `if (command == "list")` 块（第 4789–4806 行）：`bool json = leadingJson;`，循环只认 `--json`，其余以 `--` 开头的打 `未知参数: <arg>\n` + `usage(std::cerr)` 退 2、stdout 零字节，末尾 `return phraseList(path, std::cout, std::cerr, json);`（第 4805 行）。
  - `usage()`：`  phrase list [--path <文件>] [--json]\n` 在第 4679 行；说明第 4722 行 `phrase list --json 输出单行 JSON，含 entries、rows（key、text）；\n`。
  - `selftest()` 断言 47「短语 list --json」在第 3581 行，夹具就是 `phrases` 文件写成 `waijian\t外检\nyouxiang\ta"b\\c\nbadline\n`（2 条有效 + 1 坏行，`--json` 的 `entries` 为 2）；断言 56 有 `runPhrase` 的 `invoke` lambda（第 4377 行起）可照抄；新断言追加在清理 `std::filesystem::remove_all(home, ec);`（第 4665 行）之前，作新块 `// 58.` 起；既有 63 条断言不动。
  - 现有 `phraseList(...)` 调用（第 2384、2390、2989、3010、3590、3592、3808 行等）都是 3 参或 4 参，新参数必须有默认值 `false`。
- 现有 `./build/huixin-settings phrase list --quiet` 把 `--quiet` 当未知参数：退 2、stdout 零字节、stderr 首行 `未知参数: --quiet`。
- `phrase list --path <不存在的文件>` 实测退 0、stdout 零字节（`readPhraseDocument` 把缺文件当空表）；只有注释的短语表 `phrase list --path` 也是 stdout 零字节。
- `scripts/check-cli-selftest.sh` 对 `huixin-settings` 只校验 `--version`、`--selftest` 末行 `total=N pass=N fail=0`、`--help`、未知参数退 2；当前末行 `total=36 pass=36 fail=0`，`check-deb.sh` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `usage()` 把第 4679 行改成 `  phrase list [--path <文件>] [--quiet] [--json]\n`，并在第 4722 行之后相邻加一行：`phrase list --quiet 文本只输出一行汇总 entries=<n>；\n`；其它行文案与顺序不动。
2. `phraseList()` 签名末尾加 `bool quiet = false`（保留默认值，其它调用不变）。`json` 分支不动。默认文本分支：`quiet` 为真时不打条目行，只打一行 `entries=<n>\n`（`n` = `parsePhraseLine` 命中的有效行数，注释与坏行不计，与 `--json` 的 `entries` 一致；空表、只有注释或缺文件时退 0 并输出 `entries=0\n`）；读失败退 1 与错误信息不变；只读不写盘。
3. `phrase list` 解析块（第 4789 行）加 `bool quiet = false;`，在 `--json` 分支后加 `else if (arg == "--quiet") { quiet = true; continue; }`（只认精确字面量：`--quiet=1` 落入 `未知参数: ` 退 2、stdout 零字节；重复幂等、与 `--path` / `--path=` / `--json` 顺序不限；不参与互斥检查）。返回处传 `quiet`：`phraseList(path, std::cout, std::cerr, json, quiet)`。
4. `selftest()` 在现读基数上 +3 条（现为 63 → 66），新块 `// 58.` 追加在 `std::filesystem::remove_all(home, ec);` 之前：
   - 夹具：把 `phrases` 重写成与断言 47 同形的 `waijian\t外检\nyouxiang\ta"b\\c\nbadline\n`；另建 `home + "/phrases-empty.txt"`，内容只有一行注释 `# 只有注释\n`；照断言 56 写一个 `runPhrase` 的 `invoke` lambda。
   - ① `phraseList(phrases, out, err, false, true)` 退 0、`err` 空、`out.str() == "entries=2\n"`（恰一行、不含 `waijian` 与 `\t`）；同文件不带 `quiet` 的文本输出仍为 `waijian\t外检\nyouxiang\ta"b\\c\n`；文件字节读前读后相同。
   - ② 只有注释的 `phrases-empty.txt` 走 quiet：退 0、`err` 空、`out.str() == "entries=0\n"`。
   - ③ 参数面：`invoke({"list", "--path", phrases, "--quiet"})` 与 `invoke({"list", "--quiet", "--path", phrases})` 都是退 0、输出 `entries=2\n`；`--quiet --quiet` 幂等；`--json --quiet` 与 `--json` 逐字节相同（`phraseList` 直调与 CLI 各验一次）；`--quiet=1` 退 2、stdout 零字节、stderr 以 `未知参数: --quiet=1\n` 开头；缺文件 `<home>/phrases-absent.txt` 加 `--quiet` 退 0、输出 `entries=0\n`。
   既有 63 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.113` → `0.3.114`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/settings.cpp`、`VERSION`、`docs/verification/b248.md` 之外的文件；不改 `--json` 输出字段、其它子命令（`phrase add/del/export/import`、`learn *`、`list` / `get` / `set` 等）的文案与行为；不改 `--help` 其它行文案；不改退出码语义（除 quiet 文本路径）。
- 不新增外部依赖（只用标准库与现有辅助函数）。

## 交付物

- `tools/settings.cpp` 的 `phraseList()` `quiet` 参数、`usage()` 两行、`phrase list` 的 `--quiet` 分支与 3 条新 `--selftest` 断言（总数 = 开工现读 total + 3）。
- `VERSION` 第三位 +1（现为 `0.3.113` → `0.3.114`）。
- `docs/verification/b248.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/settings.cpp`、`docs/verification/b248.md`）；
  - `cat VERSION` 与 `./build/huixin-settings --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-settings --selftest` 末五条 PASS 行与末行 `total=<基数+3> pass=<基数+3> fail=0`；
  - `./build/huixin-settings --help` 的完整输出（含改后的 `phrase list [--path <文件>] [--quiet] [--json]` 行与 `phrase list --quiet 文本只输出一行汇总 ...；` 行）；
  - 真 CLI 演示（`mktemp -d` 造 `phrases.txt`：`# 注释` 一行 + `waijian\t外检`、`youxiang\ta"b\c` 两条有效 + `badline` 一行坏行，另造只有注释的 `empty.txt`）：同名 `phrase list --path <表>`、`... --quiet`、`... --quiet --quiet`、`... --quiet --json` 与 `... --json` 各贴原文与退出码；`--quiet=1` 的退出码与 `wc -c` 的 stdout 零字节；不存在路径加 `--quiet` 输出 `entries=0`；只有注释空表加 `--quiet` 输出 `entries=0`；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 `PASS huixin-settings --selftest (total=<基数+3> pass=<基数+3> fail=0)` 与 `PASS huixin-settings --version (huixin-settings <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1126 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b248.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/settings.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
