# 任务：huixin-sync restore --json——单行 JSON 列出配对码、还原份数与 dry-run 标记（task-b203，Closes #983）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`status`、`backups`、`prune` 都已有 `--json` 单行输出，`restore` 仍只打一行 `restored=learning/backups/<码> files=<N>`。脚本要拿「还原了哪一份、写了几份表、是不是 dry-run」只能切字符串。本单给 `restore` 补 `--json`，并允许与 `--dry-run` 同用；不带开关时输出逐字节不变。

## 已核实事实

均在 `origin/main 6d57bad`（`VERSION=0.3.68`，`tools/sync.cpp` 共 3259 行）上确认：

- `usage()` 的 restore 两行在 `:66-:67`：`  restore <配对码> [--dry-run] [--data-dir <根>]\n` 与 `                             把该快照里的学习表原样复制回数据根；--dry-run 只预览不写盘\n`。
- `runRestore(const std::string &code, const std::string &dataDir, bool hasDataDir, bool dryRun, std::ostream &out, std::ostream &err)` 在 `:1185-1187`，函数体到 `:1241`。
  - 非 6 位码 → `usage(err)` 退 `kExitUsage`；`resolveRoot` 空 → `kExitFail`；`learning/backups/<码>` 不存在或不是目录 → `err << "备份不存在: learning/backups/" << code` 退 `kExitFail`。
  - 三份表 `learning/backups/<码>/weights.tsv → learning/weights.tsv`、`userdict.txt → userdict.txt`、`typos.tsv → learning/typos.tsv`；快照里没有的文件跳过；`dryRun` 为真时不写盘只计数；写失败打 `恢复失败: <目标>` 退 `kExitFail`。
  - 末行 `:1238-1239` `out << "restored=learning/backups/" << code << " files=" << copied << '\n';`，随后 `:1240` `return kExitOk;`。
- `main()` 的 `restore` 分派在 `:3128-3165`：`bool dryRun = false;`（`:3132`），循环认 `--dry-run`、`--data-dir <根>`、`--data-dir=<根>`，其余以 `-` 开头或第二个位置参数 → `usage(std::cerr)` 退 `kExitUsage`；`:3163-3164` 是 `return runRestore(code, dataDir, haveDataDir, dryRun, std::cout, std::cerr);`。
- 现有 `runRestore` 调用点 5 处（全在 `selftest()`）：`:2265`（断言 23 `restore 还原三份表`）、`:2288`（断言 24 `restore 未知码退 1`）、`:2328`（断言 25 `restore 只还原快照里的文件`）、`:2686`（断言 37 `restore dry-run 只预览不写盘`）、`:2703`（断言 38 `restore dry-run 结果与真还原一致`）。
- `selftest()` 现有 **42** 条断言（`harness.check(` 共 42 处），末行 `total=42 pass=42 fail=0`；最后一条（断言 42）块在 `:2849` 收 `}`，之后是 `:2851` `std::filesystem::remove_all(work, ec);`，`:2852-2853` 打 `total=… pass=… fail=…`。新断言追加在 `:2851` 之前。
- `docs/verification/b202.md` 记录：`./build/huixin-sync --selftest` 末行 `total=42 pass=42 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 42 → 44，`check-cli-selftest.sh` 的整份计数仍是 36，`check-deb.sh` 仍是 39。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，第三位 +1）。

## 要做

1. `usage()`：把 `:66` 改成 `  restore <配对码> [--json] [--dry-run] [--data-dir <根>]\n`，`:67` 描述行末尾补 `；--json 输出单行 JSON`，其余行与退出码行原样不动。
2. `runRestore` 加 `bool json` 形参，放在 `dryRun` 之后、`out` 之前：
   `int runRestore(const std::string &code, const std::string &dataDir, bool hasDataDir, bool dryRun, bool json, std::ostream &out, std::ostream &err)`。
   - `json == false`：输出与退出码与现在逐字节相同（`restored=learning/backups/<码> files=<N>\n`）。
   - `json == true`：成功时只在最后打一行 `{"code":"<码>","files":<copied>,"dry_run":<true|false>}` 加 `\n`，其中 `dry_run` 取形参 `dryRun`（`true` / `false` 小写字面量），`files` 与现在的 `copied` 同值；`--dry-run` 与 `--json` 同用时输出同一份、仍不写盘。
   - 所有失败分支（非 6 位码、`resolveRoot` 空、备份不存在、复制失败）保持原样：错误写 `err`、stdout 零字节（失败前不输出半截 JSON）、退出码不变。
3. `main()` 的 `restore` 分派（`:3128-3165`）：加 `bool json = false;`，循环里认 `arg == "--json"` 置真（任意位置、重复出现照常接受）；其余分支与校验照旧；其他任何参数（含 `--json=1`）仍 `usage(std::cerr)` 退 `kExitUsage`。最后调用 `runRestore(code, dataDir, haveDataDir, dryRun, json, std::cout, std::cerr)`。别的子命令分派一律不动。
4. `selftest()`：
   - 现有 5 个 `runRestore` 调用点（`:2265`、`:2288`、`:2328`、`:2686`、`:2703`）在 `dryRun` 实参之后各补一个 `false`，断言名与期望文本一字不改。
   - 在断言 42 的块之后、`:2851` `std::filesystem::remove_all(work, ec);` 之前追加 2 条断言（总数 42 → 44，末行应为 `total=44 pass=44 fail=0`）：
     - 第 43 条 `restore json 列出还原份数`：新根 `restoreJsonRoot = work + "/restore-json-root"`，`learning/backups/123456/` 下写 `weights.tsv`（如 `"backup-w\n"`）与 `userdict.txt`（如 `"backup-u\n"`），当前 `learning/weights.tsv` 写不同内容、`userdict.txt` 写不同内容；调 `runRestore("123456", restoreJsonRoot, true, false, true, out, err)`；断言 `rc == kExitOk`、`err` 为空、`out == "{\"code\":\"123456\",\"files\":2,\"dry_run\":false}\n"`、`learning/weights.tsv` 与 `userdict.txt` 已还原成快照内容。detail 贴 rc/out/err。
     - 第 44 条 `restore json dry-run 不写盘`：新根 `restoreJsonDryRoot = work + "/restore-json-dry-root"`，`learning/backups/654321/weights.tsv` 写 `"snap-w\n"`，当前 `learning/weights.tsv` 写 `"live-w\n"`；调 `runRestore("654321", restoreJsonDryRoot, true, true, true, out, err)`；断言 `rc == kExitOk`、`err` 为空、`out == "{\"code\":\"654321\",\"files\":1,\"dry_run\":true}\n"`、当前 `learning/weights.tsv` 仍是 `"live-w\n"`。同一断言里再调 `runRestore("999999", restoreJsonDryRoot, true, false, true, badOut, badErr)` 断言 `rc == kExitFail`、`badOut` 为空、`badErr` 非空（未知码 stdout 零字节）。detail 贴 rc/out/err/badRc/badOut/badErr。整个块只建自己的根，不改已有断言的期望文本，不改 `Harness`。
5. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（本轮为 `0.3.69`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b203.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改不带 `--json` 时 `restore` 的任何输出字节与退出码；不改其他子命令（`pull` / `unbundle` / `diff` / `pack` / `bundle` / `backups` / `prune` / `status` / `code`）的输出格式、参数与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现家目录点目录绝对路径。

## 交付物

1. `tools/sync.cpp`：`usage()` 两行、`runRestore` 的 `json` 分支、`main()` 的 `restore` 分派、5 个既有调用点补参、2 条新断言。
2. `VERSION` 第三位 +1（`0.3.69`）。
3. 新建 `docs/verification/b203.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b203.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=44 pass=44 fail=0`）；
   - `./build/huixin-sync --help` 完整输出（含新的 `restore <配对码> [--json]` 两行）；
   - 真 CLI 演示（`mktemp -d` 造根，`learning/backups/123456/` 两份表、当前权重/词库写不同内容）：`restore 123456 --data-dir <根>` 贴 `restored=learning/backups/123456 files=2` 与退出码 0；`restore 123456 --json --data-dir <根>` 贴 `{"code":"123456","files":2,"dry_run":false}` 与退出码 0；`restore 123456 --dry-run --json --data-dir <根>` 贴 `{"code":"123456","files":2,"dry_run":true}` 且文件内容与前后 sha 一致（不写盘）；`restore 999999 --json --data-dir <根>` 贴退出码 1、stdout 0 字节、stderr `备份不存在: learning/backups/999999`；`restore 12345 --json --data-dir <根>` 贴退出码 2、stdout 0 字节；`restore 123456 --json=1 --data-dir <根>` 贴退出码 2、stdout 0 字节；`restore --json --json --data-dir <根> 123456`（重复开关 + 任意位置）贴退出码 0 与同一行 JSON；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.69_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.69_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=44 pass=44 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
4. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.69`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 3 次。第 20 轮前 `tools/sync.cpp` 的四处改动与 2 条新断言必须全部落地。

**第 10 分钟前先建 `docs/verification/b203.md` 骨架**（节标题 + 口径写满），再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
