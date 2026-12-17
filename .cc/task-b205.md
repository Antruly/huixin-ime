# 任务：huixin-sync pull --json——单行 JSON 输出三项导入计数（带 --backup 附快照码）（task-b205，Closes #989）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`status`、`backups`、`prune`、`restore`、`diff` 都已补 `--json` 单行输出，`pull` 仍只打一行 `added=… merged=… bad=…`（带 `--backup` 时再打一行 `backup=learning/backups/<码>`）。脚本拿三项计数只能切字符串。本单给 `pull` 补 `--json`；不带开关时输出逐字节不变。

## 已核实事实

均在 `origin/main 7ac3ba1`（`VERSION=0.3.70`，`tools/sync.cpp` 共 3401 行）上确认：

- `usage()` 的 pull 两行在 `:58-:59`：`  pull <导出文件> --code <6位> [--data-dir <根>] [--backup]\n` 与 `                             验配对码后把权重合并进数据根；--backup 导入前先备份已有学习表\n`。
- `runPull` 在 `:389-:391`：
  `int runPull(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool backup, std::ostream &out, std::ostream &err)`，函数体到 `:430`。
  - 非 6 位码 → `usage(err)` 退 `kExitUsage`；`loadExport` 的 IoError → 退 `kExitFail`，BadHeader → 退 `kExitUsage`；`digest.code != code` → `err << "配对码不匹配"` 退 `kExitMismatch`；`resolveRoot` 空 → 退 `kExitFail`；`backup` 时 `backupLearningTables` 失败 → 退 `kExitFail`；`importWeights` 失败 → 退 `kExitFail`。
  - 成功输出在 `:425-:429`：
    `out << "added=" << stats.added << " merged=" << stats.merged << " bad=" << stats.bad << '\n';`
    `if (backup) { out << "backup=learning/backups/" << code << '\n'; }`
  - 计数是 `huixin::GlobalLearner::ImportStats` 的 `added`、`merged`、`bad`。
- `main()` 的 `pull` 分派在 `:3017-:3066`：`--code`/`--code=`、`--data-dir`/`--data-dir=`、`--backup` 已认；其他以 `-` 开头的参数走 `usage(std::cerr)` 退 `kExitUsage`（`:3049`）；缺文件、缺码或非 6 位码 → `usage(std::cerr)` 退 `kExitUsage`；调用在 `:3064-:3065`：`return runPull(file, code, dataDir, haveDataDir, backup, std::cout, std::cerr);`。
- 现有 `runPull` 调用点 **11 处**（全在 `selftest()`）：`:1562`、`:1578`、`:1599`、`:1637`、`:2061`、`:2074`、`:2133`、`:2177`、`:2212`、`:2221`、`:2327`。
- `selftest()` 现有 **46** 条断言（`harness.check(` 共 46 处），末行 `total=46 pass=46 fail=0`；断言 46 块在 `:2981` 收 `}`，紧接着 `:2983` 是 `std::filesystem::remove_all(work, ec);`。新断言追加在 `:2983` 之前。
- 夹具：`selftest()` 里 `exportFile = work + "/weights-export.txt"`（`:1497`），正文为 `std::string(kWeightsHeader) + "\n" + fixtureBody`；`fixtureBody` 是两条合法权重行（`nihao\t你好…`、`shijie\t世界…`）加一行 `broken-line`。`:1545` 已有 `const std::string pairingCode = …`（`exportFile` 的 6 位配对码），`:1578` 断言 4 用它 + `runPull(exportFile, pairingCode, dataRoot, true, false, out, err)` 期望 `added=2 merged=0 bad=1`。
- `docs/verification/b204.md` 记录：`./build/huixin-sync --selftest` 末行 `total=46 pass=46 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 46 → 48，`check-cli-selftest.sh` 的整份计数仍是 36，`check-deb.sh` 仍是 39。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.70` → `0.3.71`）。

## 要做

1. `usage()`：把 `:58` 改成 `  pull <导出文件> --code <6位> [--json] [--data-dir <根>] [--backup]\n`，`:59` 描述行末尾补 `；--json 输出单行 JSON`，其余行与退出码行原样不动。
2. `runPull` 加 `bool json` 形参，放在 `backup` 之后、`out` 之前：
   `int runPull(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool backup, bool json, std::ostream &out, std::ostream &err)`。
   - `json == false`：输出与退出码与现在逐字节相同（含 `backup=` 行），退出码不变。
   - `json == true`：成功时只打一行 JSON 加 `\n`，不打 `added=`/`backup=` 行：
     - `backup == false`：`{"added":<added>,"merged":<merged>,"bad":<bad>}\n`；
     - `backup == true`：`{"added":<added>,"merged":<merged>,"bad":<bad>,"backup":"learning/backups/<code>"}\n`。
     字段顺序固定照此，无空格。
   - 所有失败分支（非 6 位码、读写失败、头行不对、配对码不匹配、`resolveRoot` 空、备份失败、`importWeights` 失败）保持原样：错误写 `err`、stdout 零字节（失败前不输出半截 JSON）、退出码不变。
3. `main()` 的 `pull` 分派（`:3017-:3066`）：加 `bool json = false;`，循环里认 `arg == "--json"` 置真（任意位置、重复出现照常接受）；其他任何参数（含 `--json=1`）仍走原有 `usage(std::cerr)` 退 `kExitUsage`、stdout 零字节；其余解析与校验照旧。最后调用 `runPull(file, code, dataDir, haveDataDir, backup, json, std::cout, std::cerr)`。别的子命令分派一律不动。
4. `selftest()`：
   - 现有 11 个 `runPull` 调用点（`:1562`、`:1578`、`:1599`、`:1637`、`:2061`、`:2074`、`:2133`、`:2177`、`:2212`、`:2221`、`:2327`）在 `backup` 实参之后各补一个 `false`，断言名与期望文本一字不改。
   - 在断言 46 的块之后、`:2983` `std::filesystem::remove_all(work, ec);` 之前追加 2 条断言（总数 46 → 48，末行应为 `total=48 pass=48 fail=0`）：
     - 第 47 条 `pull json 列出三项计数`：新根 `pullJsonRoot = work + "/pull-json-root"`；调 `runPull(exportFile, pairingCode, pullJsonRoot, true, false, true, out, err)`；断言 `rc == kExitOk`、`err` 为空、`out == "{\"added\":2,\"merged\":0,\"bad\":1}\n"`、`pullJsonRoot + "/learning/weights.tsv"` 含 `nihao\t你好\t`。detail 贴 rc/out/err。
     - 第 48 条 `pull json 备份列出快照码`：新根 `pullJsonBackupRoot = work + "/pull-json-backup-root"`；调 `runPull(exportFile, pairingCode, pullJsonBackupRoot, true, true, true, out, err)`；断言 `rc == kExitOk`、`err` 为空、`out == "{\"added\":2,\"merged\":0,\"bad\":1,\"backup\":\"learning/backups/" + pairingCode + "\"}\n"`、且 `std::filesystem::exists(pullJsonBackupRoot + "/learning/backups/" + pairingCode)` 为真。detail 贴 rc/out/err/exists。
     整个块只建自己的根，不改已有断言的期望文本，不改 `Harness`。
5. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（本轮为 `0.3.71`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b205.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改不带 `--json` 时 `pull` 的任何输出字节与退出码；不改其他子命令（`unbundle` / `pack` / `bundle` / `diff` / `backups` / `restore` / `prune` / `status` / `code`）的输出格式、参数与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现家目录点目录绝对路径。

## 交付物

1. `tools/sync.cpp`：`usage()` 两行、`runPull` 的 `json` 分支、`main()` 的 `pull` 分派（加 `--json`）、11 个既有调用点补参、2 条新断言。
2. `VERSION` 第三位 +1（`0.3.71`）。
3. 新建 `docs/verification/b205.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b205.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=48 pass=48 fail=0`）；
   - `./build/huixin-sync --help` 完整输出（含新的 `pull <导出文件> --code <6位> [--json]` 两行）；
   - 真 CLI 演示（`mktemp -d` 造导出文件：`# huixin-weights v1` 头 + 两条合法权重行 + 一行 `broken-line`；用 `code` 取 6 位码）：
     - `pull <文件> --code <码> --data-dir <空根 A>` 贴 `added=2 merged=0 bad=1` 与退出码 0；
     - `pull <文件> --code <码> --json --data-dir <空根 B>` 贴 `{"added":2,"merged":0,"bad":1}`（单行）与退出码 0；
     - `pull <文件> --code <码> --json --backup --data-dir <空根 C>` 贴 `{"added":2,"merged":0,"bad":1,"backup":"learning/backups/<码>"}` 与退出码 0，并贴 `ls <空根 C>/learning/backups` 证明快照目录存在；
     - 对照：`pull <文件> --code <码> --backup --data-dir <空根 D>` 贴两行 `added=2 merged=0 bad=1` / `backup=learning/backups/<码>`（证明不带 `--json` 行为未变）；
     - `pull <文件> --code <错码> --json --data-dir <空根 B>` 贴退出码 3、stdout 0 字节、stderr `配对码不匹配`；
     - `pull <文件> --code 12345 --json --data-dir <空根 B>` 贴退出码 2、stdout 0 字节；
     - `pull <文件> --code <码> --json=1 --data-dir <空根 B>` 贴退出码 2、stdout 0 字节；
     - `pull <文件> --code <码> --json --json --data-dir <空根 E>`（重复开关）贴退出码 0 与同一行 JSON；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.71_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.71_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=48 pass=48 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
4. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.71`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 3 次。第 20 轮前 `tools/sync.cpp` 的四处改动与 2 条新断言必须全部落地。

**第 10 分钟前先建 `docs/verification/b205.md` 骨架**（节标题 + 口径写满），再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
