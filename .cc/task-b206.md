# 任务：huixin-sync unbundle --json——单行 JSON 输出五项导入计数（带 --backup 附快照码）（task-b206，Closes #992）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`status`、`backups`、`prune`、`restore`、`diff`、`pull` 都已补 `--json` 单行输出，`unbundle` 仍只打一行 `weights_added=… weights_merged=… weights_bad=… userdict_added=… typos_added=…`（带 `--backup` 时再打一行 `backup=learning/backups/<码>`）。脚本拿五项计数只能切字符串。本单给 `unbundle` 补 `--json`；不带开关时输出逐字节不变。

## 已核实事实

均在 `origin/main 435a6e9`（`VERSION=0.3.71`，`tools/sync.cpp` 共 3458 行）上确认：

- `usage()` 的 unbundle 两行在 `:60`、`:61`：`  unbundle <导出文件> --code <6位> [--data-dir <根>] [--backup]\n` 与 `                             验配对码后合并权重并追加用户词库与敲错表；--backup 导入前先备份已有学习表\n`。（对照：`pull` 的两行已在 `:58`、`:59` 写成 `[--json]` 形式。）
- `runUnbundle` 在 `:765-:823`：
  `int runUnbundle(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool backup, std::ostream &out, std::ostream &err)`（`:765-:767`）。
  - 非 6 位码 → `usage(err)` 退 `kExitUsage`；`loadExport` 的 IoError → 退 `kExitFail`，BadHeader → 退 `kExitUsage`；`digest.code != code` → `err << "配对码不匹配"` 退 `kExitMismatch`；`resolveRoot` 空 → 退 `kExitFail`；`backup` 时 `backupLearningTables` 失败 → 退 `kExitFail`；`importWeights` 失败或两处 `appendUniqueLines`（`userdict.txt` / `learning/typos.tsv`）失败 → 退 `kExitFail`。
  - 成功输出在 `:814-:820`：
    `out << "weights_added=" << stats.added << " weights_merged=" << stats.merged << " weights_bad=" << stats.bad << " userdict_added=" << userdictAdded << " typos_added=" << typosAdded << '\n';`
    `if (backup) { out << "backup=learning/backups/" << code << '\n'; }`
  - 计数来源：`huixin::GlobalLearner::ImportStats` 的 `added` / `merged` / `bad`，以及两个 `std::size_t`：`userdictAdded`、`typosAdded`（`:802`、`:803`）。
- `main()` 的 `unbundle` 分派在 `:3192-:3241`：`--code`/`--code=`、`--data-dir`/`--data-dir=`、`--backup`（`:3222-:3223`）已认；其他以 `-` 开头的参数走 `usage(std::cerr)` 退 `kExitUsage`（`:3224-:3226`）；缺文件、缺码或非 6 位码 → `usage(std::cerr)` 退 `kExitUsage`（`:3235-:3238`）；调用在 `:3239-:3240`：`return runUnbundle(file, code, dataDir, haveDataDir, backup, std::cout, std::cerr);`。
- `runUnbundle` 现有调用点 **6 处**（全在 `selftest()`）：`:1737`、`:1769`、`:1795`、`:2119`、`:2149`、`:2193`（每处实参都是 `…, true, false|true, out, err)` 或跨两行）。
- `selftest()` 现有 **48** 条断言（`harness.check(` 共 48 处），末行 `total=48 pass=48 fail=0`；最后一条断言 48 块（`pull json 备份列出快照码`）之后紧接 `:3037` `std::filesystem::remove_all(work, ec);`。新断言追加在 `:3037` 之前。
- 夹具：`bundleFile = work + "/bundle.txt"`（`:1681`）、`bundleCode`（`:1691` 起，正码），`bundle` 夹具含 2 条权重行 + `userdict.txt` 一行 `会心\thuixin` + `learning/typos.tsv` 一行 `huixn\t会心`。断言 9（`:1740-:1757`）已锁定正码 unbundle 进空根的纯文本输出：`weights_added=2 weights_merged=0 weights_bad=0 userdict_added=1 typos_added=1\n`，退出码 0、stderr 空。
- `docs/verification/b205.md` 记录：`./build/huixin-sync --selftest` 末行 `total=48 pass=48 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 48 → 50，`check-cli-selftest.sh` 的整份计数仍是 36，`check-deb.sh` 仍是 39。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.71` → `0.3.72`）。

## 要做

1. `usage()`：把 `:60` 改成 `  unbundle <导出文件> --code <6位> [--json] [--data-dir <根>] [--backup]\n`，`:61` 描述行末尾补 `；--json 输出单行 JSON`，其余行与退出码行原样不动。
2. `runUnbundle` 加 `bool json` 形参，放在 `backup` 之后、`out` 之前：
   `int runUnbundle(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool backup, bool json, std::ostream &out, std::ostream &err)`。
   - `json == false`：输出与退出码与现在逐字节相同（含 `backup=` 行），退出码不变。
   - `json == true`：成功时只打一行 JSON 加 `\n`，不打旧计数行与 `backup=` 行：
     - `backup == false`：`{"weights_added":<N>,"weights_merged":<N>,"weights_bad":<N>,"userdict_added":<N>,"typos_added":<N>}\n`；
     - `backup == true`：上一步 JSON 在 `}` 前追加 `,"backup":"learning/backups/<code>"`（字段顺序固定照此，无空格）。
   - 所有失败分支（非 6 位码、读写失败、头行不对、配对码不匹配、`resolveRoot` 空、备份失败、`importWeights` 失败、两处 `appendUniqueLines` 失败）保持原样：错误写 `err`、stdout 零字节（失败前不输出半截 JSON）、退出码不变。
3. `main()` 的 `unbundle` 分派（`:3192-:3241`）：加 `bool json = false;`，在 `--backup` 分支之后、`arg.empty() || arg[0] == '-'` 落空分支之前加 `else if (arg == "--json") { json = true; }`（任意位置、重复出现照常接受）；其他任何参数（含 `--json=1`）仍走原有 `usage(std::cerr)` 退 `kExitUsage`、stdout 零字节；其余解析与校验照旧。最后调用 `runUnbundle(file, code, dataDir, haveDataDir, backup, json, std::cout, std::cerr)`。别的子命令分派一律不动。
4. `selftest()`：
   - 现有 6 个 `runUnbundle` 调用点（`:1737`、`:1769`、`:1795`、`:2119`、`:2149`、`:2193`）在 `backup` 实参之后各补一个 `false`，断言名与期望文本一字不改。
   - 在断言 48 的块之后、`:3037` `std::filesystem::remove_all(work, ec);` 之前追加 2 条断言（总数 48 → 50，末行应为 `total=50 pass=50 fail=0`）：
     - 第 49 条 `unbundle json 列出五项计数`：新根 `unbundleJsonRoot = work + "/unbundle-json-root"`；调 `runUnbundle(bundleFile, bundleCode, unbundleJsonRoot, true, false, true, out, err)`；断言 `rc == kExitOk`、`err` 为空、`out == "{\"weights_added\":2,\"weights_merged\":0,\"weights_bad\":0,\"userdict_added\":1,\"typos_added\":1}\n"`、`unbundleJsonRoot + "/learning/weights.tsv"` 含 `nihao\t你好\t`、`unbundleJsonRoot + "/userdict.txt"` 含 `会心\thuixin`、`unbundleJsonRoot + "/learning/typos.tsv"` 含 `huixn\t会心`。detail 贴 rc/out/err。
     - 第 50 条 `unbundle json 备份列出快照码`：新根 `unbundleJsonBackupRoot = work + "/unbundle-json-backup-root"`；调 `runUnbundle(bundleFile, bundleCode, unbundleJsonBackupRoot, true, true, true, out, err)`；断言 `rc == kExitOk`、`err` 为空、`out == "{\"weights_added\":2,\"weights_merged\":0,\"weights_bad\":0,\"userdict_added\":1,\"typos_added\":1,\"backup\":\"learning/backups/" + bundleCode + "\"}\n"`、且 `std::filesystem::exists(unbundleJsonBackupRoot + "/learning/backups/" + bundleCode)` 为真。detail 贴 rc/out/err/exists。
     整个块只建自己的根，不改已有断言的期望文本，不改 `Harness`。
5. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（本轮为 `0.3.72`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b206.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改不带 `--json` 时 `unbundle` 的任何输出字节与退出码；不改其他子命令（`pull` / `pack` / `bundle` / `diff` / `backups` / `restore` / `prune` / `status` / `code`）的输出格式、参数与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现家目录点目录绝对路径。

## 交付物

1. `tools/sync.cpp`：`usage()` 两行、`runUnbundle` 的 `json` 分支、`main()` 的 `unbundle` 分派（加 `--json`）、6 个既有调用点补参、2 条新断言。
2. `VERSION` 第三位 +1（`0.3.72`）。
3. 新建 `docs/verification/b206.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b206.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=50 pass=50 fail=0`）；
   - `./build/huixin-sync --help` 完整输出（含新的 `unbundle <导出文件> --code <6位> [--json]` 两行）；
   - 真 CLI 演示（`mktemp -d` 造数据根与 bundle：写 `userdict.txt` 一行 `会心\thuixin` 与 `learning/typos.tsv` 一行 `huixn\t会心`，用 `bundle` 导出并取 6 位码）：
     - `unbundle <文件> --code <码> --data-dir <空根 A>` 贴 `weights_added=2 weights_merged=0 weights_bad=0 userdict_added=1 typos_added=1` 与退出码 0；
     - `unbundle <文件> --code <码> --json --data-dir <空根 B>` 贴 `{"weights_added":2,"weights_merged":0,"weights_bad":0,"userdict_added":1,"typos_added":1}`（单行）与退出码 0；
     - `unbundle <文件> --code <码> --json --backup --data-dir <空根 C>` 贴 `{"weights_added":2,"weights_merged":0,"weights_bad":0,"userdict_added":1,"typos_added":1,"backup":"learning/backups/<码>"}` 与退出码 0，并贴 `ls <空根 C>/learning/backups` 证明快照目录存在；
     - 对照：`unbundle <文件> --code <码> --backup --data-dir <空根 D>` 贴两行 `weights_added=2 …` / `backup=learning/backups/<码>`（证明不带 `--json` 行为未变）；
     - `unbundle <文件> --code <错码> --json --data-dir <空根 B>` 贴退出码 3、stdout 0 字节、stderr `配对码不匹配`；
     - `unbundle <文件> --code 12345 --json --data-dir <空根 B>` 贴退出码 2、stdout 0 字节；
     - `unbundle <文件> --code <码> --json=1 --data-dir <空根 B>` 贴退出码 2、stdout 0 字节；
     - `unbundle <文件> --code <码> --json --json --data-dir <空根 E>`（重复开关）贴退出码 0 与同一行 JSON；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.72_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.72_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=50 pass=50 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
4. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.72`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 3 次。第 20 轮前 `tools/sync.cpp` 的四处改动与 2 条新断言必须全部落地。

**第 10 分钟前先建 `docs/verification/b206.md` 骨架**（节标题 + 口径写满），再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
