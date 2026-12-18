# 任务：b240——backup --quiet 配合 --keep 只输出一行汇总（task-b240，Closes #1097）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync backup --keep <N>` 文本模式打两行：首行计数 `code=… files=… bytes=…`，第二行 `kept=… removed=…`；脚本只想取一行汇总时得自己拼。本单给 `backup` 补 `--quiet`：与 `--keep` 同用时文本合并成一行 `code=… files=… bytes=… kept=… removed=…`；不带 `--keep` 时输出逐字节不变；JSON 本就单行，加不加 `--quiet` 逐字节相同；`--quiet` 只认精确字面量、可重复、顺序不限，与 `--json` / `--dry-run` / `--keep` / `--data-dir` 任意组合。

## 已核实事实

- `origin/main` = `f3b8749`（b239 已合，`VERSION=0.3.105`，`./build/huixin-sync --selftest` 末行为 `total=176 pass=176 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.106`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 180）。
- `tools/sync.cpp`（`origin/main`，12938 行；动手前按函数名/文案 grep 复核，合入后行号整体有位移）：
  - `usage()` 里 `backup` 两行在第 65–66 行：第 65 行 `"  backup [--json] [--dry-run] [--keep <N>] [--data-dir <根>]\n"`，第 66 行说明以「…--keep 打完快照后只留最近 N 份（含新快照）；--json 输出单行 JSON」结尾。其它子命令行一律不动。
  - `runBackup` 定义在第 2434–2502 行：`int runBackup(const std::string &dataDir, bool hasDataDir, bool json, bool dryRun, int keep, std::ostream &out, std::ostream &err)`。
    - 文本分支第 2495–2500 行：先 `out << "code=" << code << " files=" << files << " bytes=" << material.size() << '\n';`，`if (keep > 0)` 时再 `out << "kept=" << kept << " removed=" << removed.size() << '\n';`。
    - JSON 分支第 2479–2494 行：`{"code":…,"files":…,"bytes":…`，`dryRun` 时追加 `,"dry_run":true}`；否则追加 `,"path":"learning/backups/<码>"`，`keep > 0` 时再追加 `,"keep":N,"kept":K,"removed":R`，末行 `}\n`。
  - backup 参数解析内联在 `main()` 第 12741–12810 行（不是独立 `runBackupCommand`）：局部 `bool haveDataDir/json/dryRun; int keep; std::string dataDir;`，第 12808–12809 行 `return runBackup(dataDir, haveDataDir, json, dryRun, keep, std::cout, std::cerr);`；未知 `-` 开头参数走 `usage(std::cerr)` 退 2。
  - 现有 backup 自检断言：65–68 在第 5459–5585 行附近（`backup --dry-run 文本与真备份相同且不建目录` / `--json` / 空根 / 码与字节一致）；137–140 在第 9841–10118 行（137 期望两行字符串 `expected = "code=" + code + " files=3 bytes=" + ... + "\nkept=2 removed=2\n"`；138 json 追加键且 keep=0 不变；139/140 用 `/proc/self/exe` + `std::system` 起子进程验退 2）。
  - `selftest()` 末条断言（编号 176）在第 12575–12647 行，第 12649 行 `std::filesystem::remove_all(work, ec);`，第 12650 行打印 `total=`。新断言追加在 176 块之后、`remove_all` 之前，编号 177–180。
- 现有 `./build/huixin-sync backup --keep 2 --quiet --data-dir <根>` 把 `--quiet` 当未知参数：`usage(std::cerr)` 退 2、stdout 零字节。
- 现有 `backup --keep 2` 文本 = `code=<码> files=<n> bytes=<n>\nkept=<k> removed=<r>\n` 两行；`backup --json --keep 2` 单行 JSON；不带 `--keep` 文本一行、`--json` 单行。

## 要做

1. `usage()` 第 65–66 行：用法行改为 `"  backup [--json] [--dry-run] [--keep <N>] [--quiet] [--data-dir <根>]\n"`，说明末尾（`--json 输出单行 JSON` 之后）补「；--quiet 配合 --keep：文本只输出一行汇总（code=… files=… bytes=… kept=… removed=…）」；其它子命令用法与说明不动。
2. `runBackup` 签名在 `err` 之后加 `bool quiet = false`（既有调用点保持默认行为）：
   - 文本 + `keep > 0` + `quiet`：只输出一行 `code=<code> files=<files> bytes=<bytes> kept=<kept> removed=<removed>\n`（等于不带 `quiet` 时两行用单个空格拼接、去掉第二行换行后在末尾补 `\n`）；
   - 文本 + `keep == 0` + `quiet`：与不带 `quiet` 逐字节一致（本就一行；`--dry-run` 也一样）；
   - 不带 `quiet`：文本输出逐字节不变（`--keep` 仍两行）；
   - JSON 分支：无论 `quiet` 与否逐字节不变（本就单行，不删字段）。
3. `main()` 的 backup 参数解析（第 12741–12810 行）：加 `bool quiet = false;` 与 `else if (arg == "--quiet") { quiet = true; }`；只认精确字面量（`--quiet=1` 落到未知参数分支退 2、stdout 零字节），可重复幂等、顺序不限，与 `--json` / `--dry-run` / `--keep` / `--keep=` / `--data-dir` / `--data-dir=` 任意组合；`keep > 0 && dryRun` 仍退 2；透传 `quiet` 到 `runBackup`。
4. `--selftest` 在现读基数上 +4 条（现为 176 → 180），夹具放 `work` 下独立子目录，编号 177–180：
   ① 文本 `--keep 2 --quiet`：照 137 夹具造 3 份表 + 3 个旧快照目录（独立目录，如 `work + "/backup-quiet-text-root"`），`runBackup(root, true, false, false, 2, out, err, true)` 退 0、stderr 空，输出恰为一行 `code=<码> files=3 bytes=<n> kept=2 removed=2\n`（`code` 由同夹具材料算，或与独立非 quiet 根的两行输出按空格拼接相比逐字节相等）；并核新快照目录存在、old1/old2 已删、old3 保留、三份表字节不变；
   ② 无 `--keep` 与 JSON 口径：`backup` 文本 + `quiet`（keep=0）与非 quiet 逐字节相同；`--json --keep 2 --quiet` 与非 quiet 单行 JSON 逐字节相同；`--json --quiet`（keep=0）与非 quiet 逐字节相同。**每次调用各用内容相同、旧目录数量相同的独立根**——同一根连跑两次因第一次已裁剪，第二次 `kept/removed` 计数会变（实测第二次 `removed=0`），别在同一根里比两次输出；
   ③ `--dry-run --quiet`：独立根，`runBackup(root, true, false, true, 0, out, err, true)` 退 0、stderr 空、输出与非 quiet dry-run 文本逐字节一致、不建 `learning/backups` 目录；`runBackup(root, true, true, true, 0, out, err, true)` 与非 quiet dry-run JSON 一致；
   ④ 参数面（起子进程，照 139/140 的 `/proc/self/exe` + `std::system` 写法，各用独立根）：`backup --keep 2 --quiet --data-dir '<根>'` 退 0、stdout 恰一行且与直接调用期望相同、stderr 空；`backup --quiet=1 --data-dir '<根>'` 退 2、stdout 零字节、stderr 非空且根文件清单未变；`backup --keep 2 --quiet --quiet --data-dir '<根>'` 与单次 `--quiet` 输出相同；`--quiet` 放最前（`backup --quiet --keep 2`）与放最后输出相同；不带 `--quiet` 的 `backup --keep 2` 仍是两行旧口径。既有 176 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.105` → `0.3.106`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b240.md` 之外的文件；不改其它子命令用法与行为；不改不带 `--quiet` 时 `backup` 的任何输出（文本两行/一行、JSON、`--dry-run`、错误路径）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/sync.cpp` 的 `usage()` backup 两行、`runBackup` 的 `quiet` 参数与文本合并分支、`main()` backup 参数解析的 `--quiet`、4 条新 `--selftest` 断言（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（现为 `0.3.105` → `0.3.106`）。
- `docs/verification/b240.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b240.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `backup` 两行（含 `--quiet` 说明）；
  - 真 CLI 演示（`mktemp -d` 造含三份表与三个旧快照目录的数据根）：`backup --keep 2` 原文（两行）；独立同构根 `backup --keep 2 --quiet` 原文（仅一行）；`backup --json --keep 2` 与 `--json --keep 2 --quiet` 各一行原文（逐字节相同）；`backup --quiet`（无 `--keep`）一行原文；`backup --dry-run --quiet` 一行原文且 `learning/backups` 不存在；`backup --quiet=1` 的退出码与 `wc -c` stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 sync 的 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)` 与 `PASS huixin-sync --version (huixin-sync <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1097 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b240.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
