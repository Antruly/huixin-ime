# 任务：b243——huixin-dict list --quiet：文本只输出总计行（task-b243，Closes #1110）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-dict list` 文本模式逐行列出全部条目、末尾再打 `total=<n> bad=<m>`；脚本只要计数时得自己数行或 `awk`。本单给 `list` 补 `--quiet`：文本只输出总计行 `total=<n> bad=<m>`（不列条目）；JSON 本就单行，加不加 `--quiet` 逐字节相同；`--quiet` 只认精确字面量、可重复、顺序不限，与 `--json` / `--path` / `--data-dir` 任意组合；其它子命令（add / remove / export / import）加 `--quiet` 一律当用法错误退 2、stdout 零字节。

## 已核实事实

- `origin/main` = `b386647`（b242 已合，`VERSION=0.3.108`；`./build/huixin-dict --selftest` 末行为 `total=8 pass=8 fail=0`；`./build/huixin-sync --selftest` 末行为 `total=188 pass=188 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.109`）；先跑 `./build/huixin-dict --selftest | tail -1` 现读 total，本单新增 3 条后总数 = 现读值 + 3（现为 11）。
- `tools/dict.cpp`（`origin/main`，818 行；动手前按函数名/文案 grep 复核）：
  - `usage()` 第 32–45 行；`list` 用法在第 37 行：`"  list [--json]                  列全部条目，末尾 total=<n> bad=<m>\n"`。其它子命令用法与 `--json` / `--path` / `--data-dir` 说明行不动。
  - `dictList(const std::string &path, std::ostream &out, std::ostream &err)` 定义在第 171–197 行：逐条 `out << word << '\t' << pinyin << '\n'`，末尾第 195 行 `out << "total=" << total << " bad=" << bad << '\n';`。
  - `main()` 第 721 行起：第 732 行 `const std::string command = argv[1];`；第 743–775 行参数循环只摘 `--json` / `--path[=]` / `--data-dir[=]`，其余压入 `args`；第 777–788 行 `if (command == "list")` 检查 `args.empty()` 后调 `dictListJson`/`dictList`；其它子命令按 `args` 个数校验。
  - `selftest()` 第 538 行起，现有 8 条断言（第 563–711 行的 `// 1.` … `// 8.`），第 713 行 `std::filesystem::remove_all(home, ec);`，第 714 行打印 `total=`。新断言 9–11 追加在 8 之后、`remove_all` 之前。第 3 条夹具（第 588–607 行）的文件内容为 `你好\tnihao\n坏行无制表符\n`，文本输出 `你好\tnihao\ntotal=1 bad=1\n`。
- 现有 `./build/huixin-dict list --quiet --path <文件>` 把 `--quiet` 当位置参数：`list` 分支因 `!args.empty()` 走 `usage(std::cerr)` 退 2、stdout 零字节；`add <词> <拼音> --quiet` 因参数个数不符也退 2。
- `scripts/check-cli-selftest.sh` 对 `huixin-dict` 只校验 `--version`、`--selftest` 末行 `total=N pass=N fail=0`、`--help`、未知参数退 2；`--no-such-flag` 作为命令名走后置 `usage(std::cerr)`，不受本单改动影响。

## 要做

1. `usage()` 第 37 行改为 `"  list [--json] [--quiet]            列全部条目，末尾 total=<n> bad=<m>；--quiet 文本只输出总计行\n"`（对齐不要求逐空格，但须含 `[--quiet]` 与说明）；其它行不动。
2. `dictList` 签名末尾加 `bool quiet = false`：
   - `quiet == true` 时文本不输出任何条目行，只输出 `total=<n> bad=<m>\n`（计数口径与坏行判定不变）；
   - `quiet == false` 输出逐字节不变；
   - 读取失败时错误信息与退出码不变（`quiet` 不影响错误路径）。
3. `main()` 参数解析：加 `bool quiet = false;` 与 `else if (arg == "--quiet") { quiet = true; }`（放在 `--json` 分支旁）；只认精确字面量，`--quiet=1` 不匹配、落入 `args`，`list` 因 `!args.empty()` 退 2，其它子命令按原本参数个数校验退 2；重复幂等、顺序不限；`--quiet` 仅对 `list` 生效：在所有非 `list` 分支之前加 `if (quiet && command != "list") { usage(std::cerr); return kExitUsage; }`（放在 `resolvePath` 之前或之后均可，但必须在任何写盘动作之前，且 stdout 零字节）；`list` 分支在非 JSON 时把 `quiet` 传给 `dictList`；`list --json --quiet` 仍走 `dictListJson`，输出与不带 `--quiet` 的 `--json` 逐字节相同。`--path` 优先于 `--data-dir` 的既有行为不变。
4. `--selftest` 在现读基数上 +3 条（现为 8 → 11），编号 9–11，夹具放 `work` 下独立子目录：
   ① quiet 文本与旧口径：照第 3 条夹具写 `work + "/quiet-list.txt"`（`你好\tnihao\n坏行无制表符\n`），`dictList(f, out, err, true)` 退 0、stderr 空、输出恰为 `total=1 bad=1\n`；同一文件 `dictList(f, out2, err2)`（默认 `quiet=false`）输出仍是 `你好\tnihao\ntotal=1 bad=1\n`；
   ② 空/缺文件：`dictList(work + "/quiet-missing.txt", out, err, true)` 退 0、stderr 空、输出 `total=0 bad=0\n`；再写一个只有坏行的文件（如 `坏1\n坏2\n`），quiet 输出 `total=0 bad=2\n`；
   ③ 子进程参数面：按 `/proc/self/exe` 读自身路径、`std::system` 起子进程（命令末尾 `; echo $? > '<rc文件>'` 取退出码，不需要 `sys/wait.h`），各用 `work` 下独立夹具文件与独立输出/rc 文件：
     - `list --quiet --path '<f>'` 退 0、stdout 恰为 `total=1 bad=1\n`、stderr 空；
     - `list --quiet --quiet --path '<f>'` 与单次 `--quiet` 输出相同；`list --quiet --path '<f>'` 把 `--quiet` 放最前（`list --quiet --path ...`）与 `list --path '<f>' --quiet` 放最后输出相同；
     - `list --json --quiet --path '<f>'` 与 `list --json --path '<f>'` 逐字节相同；
     - `add 新词 xinci --quiet --path '<g>'` 退 2、stdout 零字节、stderr 非空、`<g>` 未创建；`list --quiet=1 --path '<f>'` 退 2、stdout 零字节、stderr 非空。
   既有 8 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.108` → `0.3.109`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/dict.cpp`、`VERSION`、`docs/verification/b243.md` 之外的文件；不改其它子命令用法与行为；不改不带 `--quiet` 时 `list` 的任何输出（文本条目+总计行、JSON、错误路径）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/dict.cpp` 的 `usage()` list 两行、`dictList` 的 `quiet` 参数与文本分支、`main()` 的 `--quiet` 解析与非 `list` 拒绝、3 条新 `--selftest` 断言（总数 = 开工现读 total + 3）。
- `VERSION` 第三位 +1（现为 `0.3.108` → `0.3.109`）。
- `docs/verification/b243.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/dict.cpp`、`docs/verification/b243.md`）；
  - `cat VERSION` 与 `./build/huixin-dict --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-dict --selftest` 末五条 PASS 行与末行 `total=<基数+3> pass=<基数+3> fail=0`；
  - `./build/huixin-dict --help` 里 `list` 那一行（含 `--quiet` 说明）；
  - 真 CLI 演示（`mktemp -d` 造含 `你好\tnihao` 与一行坏行的词库文件）：`list --path <文件>` 原文（条目 + 总计行）；`list --quiet --path <文件>` 原文（仅总计行一行）；`list --json --path <文件>` 与 `list --json --quiet --path <文件>` 各一行原文（逐字节相同）；`list --quiet --quiet --path <文件>` 与单次相同；`list --quiet=1 --path <文件>` 的退出码与 `wc -c` stdout 零字节；`add 新词 xinci --quiet --path <新文件>` 的退出码、stdout 零字节与文件未建；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 `PASS huixin-dict --selftest (total=<基数+3> pass=<基数+3> fail=0)` 与 `PASS huixin-dict --version (huixin-dict <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1110 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b243.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/dict.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
