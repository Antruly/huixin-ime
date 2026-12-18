# 任务：b242——unbundle --quiet 配合 --backup / --keep 只输出一行汇总（task-b242，Closes #1103）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync unbundle --backup` 文本模式打两行：首行 `weights_added=… weights_merged=… weights_bad=… userdict_added=… typos_added=…`，第二行 `backup=learning/backups/<码>`（带 `--keep` 时还带 `kept=… pruned=…`）；`--from-backup` 模式同样两行（第二行的码取当前表摘要 `newBackupCode`）。脚本只想取一行汇总时得自己拼。本单按 b241（`pull --quiet`）同一口径给 `unbundle` 补 `--quiet`：与 `--backup` 同用时文本合并成一行；不带 `--backup` 时输出逐字节不变；JSON 本就单行，加不加 `--quiet` 逐字节相同；`--quiet` 只认精确字面量、可重复、顺序不限，与 `--json` / `--backup` / `--keep` / `--verify` / `--from-backup` / `--data-dir` 任意组合。

## 已核实事实

- `origin/main` 已含 b241（`VERSION=0.3.107`，`./build/huixin-sync --selftest` 末行为 `total=184 pass=184 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.108`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 188）。
- `tools/sync.cpp`（`origin/main`，约 14080 行；动手前按函数名/文案 grep 复核，行号以现读为准）：
  - `usage()` 里 `unbundle` 两行（约 61–62 行）：第 61 行 `"  unbundle <导出文件> --code <6位> | --from-backup <配对码>|latest [--json] [--data-dir <根>] [--backup] [--keep <N>] [--verify]\n"`，第 62 行说明含「…`--backup` 导入前先给当前学习表打一份快照…输出 backup= 行/键；`--keep` 仅与 `--backup` 同用…；`--json` 输出单行 JSON」。
  - `runUnbundle`（约 1495 行起）：`int runUnbundle(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool backup, bool json, std::ostream &out, std::ostream &err, int keep = 0)`。文本分支先输出 `weights_added=… weights_merged=… weights_bad=… userdict_added=… typos_added=…\n`，`if (backup)` 时再输出 `backup=learning/backups/<码>`，`keep > 0` 时追加 ` kept=<k> pruned=<p>`，末尾换行；JSON 分支含 `weights_added` / `weights_merged` / `weights_bad` / `userdict_added` / `typos_added`，`backup` 时追加 `"backup":"learning/backups/<码>"`，`backup && keep > 0` 时追加 `"keep":N,"kept":K,"pruned":P`。
  - `runUnbundleFromBackup`（约 1587 行起）：`int runUnbundleFromBackup(const std::string &backupCode, const std::string &dataDir, bool hasDataDir, bool backup, bool verify, bool json, std::ostream &out, std::ostream &err, int keep = 0)`。文本/JSON 形状与 `runUnbundle` 相同，但备份码用 `newBackupCode`。
  - `runUnbundleCommand`（约 1729 行起）：参数解析循环里 `--backup`、`--verify`、`--json` 分支紧邻；未知 `-` 开头参数走 `usage(err)` 退 2；之后 `if (keep > 0 && !backup)` 退 2；`if (haveFromBackup)` 分支调 `runUnbundleFromBackup(..., keep)`；末尾 `if (verify)` 退 2、缺文件/码退 2，再调 `runUnbundle(..., keep)`。
  - `main()` 的 `unbundle` 分派把 `argv[2..]` 收成 `std::vector<std::string> args` 后调 `runUnbundleCommand(args, std::cout, std::cerr)`。
  - 现有 unbundle 相关自检：149–152（`unbundle --backup --keep` 文本裁剪、JSON 追加键、非法 `--keep`、`--from-backup --backup --keep`），夹具直接复用 `runUnbundle(exportPath, exportCode, root, true, true, false, out, err, 2)` 与 `runUnbundleFromBackup(code, root, true, true, false, out, err, 2)` 的写法。
  - `selftest()` 末条断言 184 之后是 `std::filesystem::remove_all(work, ec);` 与打印 `total=`；新断言 185–188 追加在 184 块之后、`remove_all` 之前。
- 现有 `./build/huixin-sync unbundle <任意文件> --code 123456 --quiet --data-dir <根>` 把 `--quiet` 当未知参数：`usage(std::cerr)` 退 2、stdout 零字节。
- 现有文本口径：`unbundle <导出文件> --code <码>` 文本一行 `weights_added=<a> weights_merged=<m> weights_bad=<b> userdict_added=<u> typos_added=<t>\n`；`--backup` 再加第二行 `backup=learning/backups/<新码>\n`；`--backup --keep 2` 第二行 `backup=learning/backups/<新码> kept=<k> pruned=<p>\n`；`--from-backup` 同形（码为 `newBackupCode`）；`--json` 始终单行。

## 要做

1. `usage()` 的 `unbundle` 两行：用法行在 `[--keep <N>]` 后加 `[--quiet]`（变为 `"  unbundle <导出文件> --code <6位> | --from-backup <配对码>|latest [--json] [--data-dir <根>] [--backup] [--keep <N>] [--quiet] [--verify]\n"`），说明行末尾（`--json 输出单行 JSON` 之前或之后紧邻）补「；--quiet 配合 --backup：文本只输出一行汇总（weights_added=… merged=… bad=… userdict=… typos=… backup=… …）」；其它子命令用法与说明不动。
2. `runUnbundle` 签名在 `keep` 之后加 `bool quiet = false`（既有调用点保持默认行为）；`runUnbundleFromBackup` 同样加 `bool quiet = false`：
   - 文本 + `backup` + `quiet`：只输出一行 `weights_added=<a> weights_merged=<m> weights_bad=<b> userdict_added=<u> typos_added=<t> backup=learning/backups/<码>[ kept=<k> pruned=<p>]\n`（等于不带 `quiet` 时两行用单个空格拼接、去掉首行换行后在末尾保留 `\n`；`--from-backup` 的码仍为 `newBackupCode`）；
   - 文本 + 非 `backup` + `quiet`：与不带 `quiet` 逐字节一致（本就一行）；
   - 不带 `quiet`：文本输出逐字节不变（`--backup` 仍两行）；
   - JSON 分支：无论 `quiet` 与否逐字节不变（本就单行，不删字段）。
3. `runUnbundleCommand`：加 `bool quiet = false;` 与 `else if (arg == "--quiet") { quiet = true; }`；只认精确字面量（`--quiet=1` 落未知参数分支退 2、stdout 零字节），可重复幂等、顺序不限；`--from-backup` 与文件模式两条路径都把 `quiet` 透传给对应函数；`keep > 0 && !backup` 仍退 2，`--verify` 的文件模式仍退 2，行为不变。
4. `--selftest` 在现读基数上 +4 条（现为 184 → 188），夹具放 `work` 下独立子目录，编号 185–188：
   ① 文件模式 `--backup --keep 2 --quiet`：造两个同构独立根（三份当前表 + 同一份 bundle 导出文件 + 三个按时间排序的旧快照目录），一侧 `runUnbundle(exportPath, exportCode, root, true, true, false, out, err, 2, true)`、另一侧不带 quiet 同一调用；两者都退 0、stderr 空；quiet 输出恰为一行（换行符个数为 1），且与不带 quiet 的两行输出把第一个 `\n` 换成空格后逐字节相等；两棵根 `learning/backups` 目录项集合一致、weights/userdict/typos 字节与预期一致；
   ② 无 `--backup` 与 JSON 口径（每次调用各用独立同构根，导入会改表，别在同一根里连跑两次）：`runUnbundle(..., backup=false, quiet=true)` 与不带 quiet 输出逐字节相同；`runUnbundle(..., backup=true, keep=2, quiet=true)` 与不带 quiet 的 JSON 逐字节相同；`runUnbundle(..., backup=false, quiet=true)` 与不带 quiet 的 JSON 逐字节相同；
   ③ `--from-backup` 路径：造合法快照与两个同构当前根，`runUnbundleFromBackup(code, root, true, true, false, out, err, 2, true)` 与不带 quiet 的调用（另一根）比较：quiet 一行且等于两行空格拼接；不带 `--backup` 的 from-backup quiet/非 quiet 逐字节相同；JSON 相同；`verify=true` + `--quiet`（快照未篡改）退 0 且输出与不带 `--verify` 的 quiet 相同；篡改快照后 `verify=true` + `--quiet` 仍退 3、stderr 非空、当前表字节不变；
   ④ 参数面（可用 `runUnbundleCommand` 直调）：`unbundle <导出文件> --code <码> --backup --keep 2 --quiet --data-dir <根>` 退 0、stdout 恰一行且与期望相等、stderr 空；`unbundle <导出文件> --code <码> --backup --quiet=1 --data-dir <根>` 退 2、stdout 零字节、stderr 非空且根下文件清单未变；`--quiet --quiet`（重复）与单次输出相同；`--quiet` 放最前与放最后输出相同；不带 `--quiet` 的 `unbundle ... --backup --keep 2` 仍是两行旧口径；`unbundle ... --quiet`（无 `--backup`）退 0 且与不带 `--quiet` 逐字节相同；`unbundle ... --keep 2 --quiet`（无 `--backup`）仍退 2。既有 184 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.107` → `0.3.108`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b242.md` 之外的文件；不改其它子命令用法与行为；不改不带 `--quiet` 时 `unbundle` 的任何输出（文本两行/一行、JSON、`--from-backup`、`--verify`、错误路径）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/sync.cpp` 的 `usage()` unbundle 两行、`runUnbundle` 与 `runUnbundleFromBackup` 的 `quiet` 参数与文本合并分支、`runUnbundleCommand` 的 `--quiet` 解析与透传、4 条新 `--selftest` 断言（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（现为 `0.3.107` → `0.3.108`）。
- `docs/verification/b242.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b242.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `unbundle` 两行（含 `--quiet` 说明）；
  - 真 CLI 演示（`mktemp -d` 造含三份表与旧快照目录的数据根，`bundle` 得导出文件与码）：`unbundle <导出文件> --code <码> --backup --keep 2` 原文（两行）；独立同构根 `unbundle ... --backup --keep 2 --quiet` 原文（仅一行）；`unbundle ... --json --backup --keep 2` 与加 `--quiet` 各一行原文（逐字节相同）；`unbundle ... --quiet`（无 `--backup`）一行原文；`unbundle ... --from-backup latest --backup --quiet` 一行原文；`unbundle ... --backup --quiet=1` 的退出码与 `wc -c` stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 sync 的 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)` 与 `PASS huixin-sync --version (huixin-sync <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1103 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b242.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
