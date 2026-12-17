# 任务：huixin-sync backups --json——单行 JSON 列出快照码、份数与最新一份（task-b201，Closes #977）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`backups` 现在只按行打印 6 位快照配对码（字典序）。脚本要取份数、最新一份或按条目消费时只能自己数行、切行。本单给 `backups` 加 `--json`：单行 JSON 输出份数、字典序最大码与全部码；不带开关时输出逐字节不变。

## 已核实事实

均在 `origin/main 1c8b43d`（`VERSION=0.3.66`，`tools/sync.cpp` 共 3093 行）上确认：

- `usage()` 在 `:49`，到 `:75` 结束。`backups` 两行在 `:64-:65`：`  backups [--data-dir <根>]\n` 与 `                             列出 learning/backups/ 下的快照配对码（字典序）\n`；`status` 两行 `:70-:71` 已带 `--json`，可照它的写法。
- `runBackups(const std::string &dataDir, bool hasDataDir, std::ostream &out, std::ostream &err)` 在 `:1136-1166`：`resolveRoot` 空 → `kExitFail`；`learning/backups` 不是目录 → 直接 `kExitOk`（不输出）；只收名为 6 位数字且是目录的条目（`isSixDigits(name)`），`std::sort` 后逐行 `code << '\n'`，返回 `kExitOk`。
- `runStatus` 的 JSON 写法在 `:1348-1356`：`out << "{\"weights\":" << … << ",\"latest\":\"" << latest << "\"}\n";`，空根 `latest` 是 `"-"`（`:1343-1344`）。`backups --json` 的 JSON 形态与它保持同一套转义/换行习惯（单行、结尾 `\n`），但字段独立为 `backups` / `latest` / `codes`。
- `main()` 的 `backups` 分派在 `:2943-2964`：循环认 `--data-dir <根>` / `--data-dir=<根>`，其他 `-` 开头的参数（含 `--json=1`）`usage(std::cerr)` 退 `kExitUsage`；最后 `:2963` 是 `return runBackups(dataDir, haveDataDir, std::cout, std::cerr);`。
- `runBackups` 现有 3 个自检调用点：`:2179`（断言 22，backups 列出快照）、`:2190`（同断言 22 的空根分支）、`:2963` 是 main 分派。
- `selftest()` 现有 **38** 条断言（`harness.check` 共 38 处），末行 `total=38 pass=38 fail=0`。断言 38 的块在 `:2663-2688`，`:2691` 是 `std::filesystem::remove_all(work, ec);`，`:2692-2693` 打 `total=… pass=… fail=…`；新断言追加在 `remove_all` 之前。
- b200 验收文档（`docs/verification/b200.md`）记录：`./build/huixin-sync --selftest` 末行 `total=38 pass=38 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 38 → 40，`check-cli-selftest.sh` 的整份计数仍是 36，`check-deb.sh` 仍是 39。
- 仓库惯例每个进 main 的 PR 第三位 +1（`0.3.66` → `0.3.67`）。

## 要做

1. `usage()`：把 `:64-:65` 两行改成（其余行与退出码行原样不动）：
   - `  backups [--json] [--data-dir <根>]\n`
   - `                             列出 learning/backups/ 下的快照配对码（字典序）；--json 输出单行 JSON\n`
2. `runBackups` 加 `bool json` 形参，放在 `hasDataDir` 之后、`out` 之前：
   `int runBackups(const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`。
   - `json == false`：输出与现在逐字节相同（每行一个码，空根不输出），退出码不变。
   - `json == true`：输出一行 `{"backups":<codes.size()>,"latest":"<latest>","codes":["<码1>","<码2>",...]}` 加 `\n`；`codes` 按字典序；空列表时 `latest` 为 `"-"`、`codes` 为 `[]`（即 `{"backups":0,"latest":"-","codes":[]}`）；`latest` 取非空 `codes` 的最后一个（字典序最大）。仅扫描与排序，不写盘、不建目录。
   - 只收 6 位数字目录的口径不变；`learning/backups` 缺失或不是目录时按空列表处理（`json` 模式下也打印 `{"backups":0,"latest":"-","codes":[]}`），退出码 0。
3. `main()` 的 `backups` 分派（`:2943-2964`）：加 `bool json = false;`，循环里在 `--data-dir` 分支之前认 `arg == "--json"` 置真（任意位置、重复出现照常接受）；`--data-dir` 及其校验照旧；其他任何 `-` 开头的参数（含 `--json=1`）仍 `usage(std::cerr)` 退 `kExitUsage`。最后调用 `runBackups(dataDir, haveDataDir, json, std::cout, std::cerr)`。别的子命令分派一律不动。
4. `selftest()`：
   - 现有 2 个 `runBackups` 调用点（`:2179`、`:2190`）各补一个 `false` 形参，断言名与期望文本一字不改。
   - 在断言 38 的块之后、`:2691` `std::filesystem::remove_all(work, ec);` 之前追加 2 条断言（总数 38 → 40，末行应为 `total=40 pass=40 fail=0`）：
     - 第 39 条 `backups json 空根计数为零`：新根 `backupsJsonEmptyRoot = work + "/backups-json-empty-root"`（不建 `learning/backups`）；调 `runBackups(backupsJsonEmptyRoot, true, true, out, err)`；断言 `rc == kExitOk`、`err` 为空、`out == "{\"backups\":0,\"latest\":\"-\",\"codes\":[]}\n"`。断言名 `backups json 空根计数为零`，detail 贴 rc/out/err。
     - 第 40 条 `backups json 列出快照`：新根 `backupsJsonRoot = work + "/backups-json-root"`；在 `learning/backups/` 下建目录 `111111`、`222222`、`333333` 与非 6 位目录 `123`，再写一个文件 `notes.txt`；先取 `before = snapshotRoot(backupsJsonRoot)`，调 `runBackups(backupsJsonRoot, true, true, out, err)`，再取 `after`；断言 `rc == kExitOk`、`err` 为空、`out == "{\"backups\":3,\"latest\":\"333333\",\"codes\":[\"111111\",\"222222\",\"333333\"]}\n"`、`before == after`。断言名 `backups json 列出快照`，detail 贴 rc/out/err/same。
   - 不改已有断言的期望文本，不改 `Harness`。
5. `VERSION` 写 `0.3.67`。
6. 新建 `docs/verification/b201.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b201.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=40 pass=40 fail=0`）；
   - `./build/huixin-sync --help` 完整输出（含新的 `backups [--json]` 两行）；
   - 真 CLI 演示（`/tmp` 下造根）：造 `<根>/learning/backups/{111111,222222,333333}` 目录、非 6 位目录 `123` 与文件 `notes.txt` → `backups --data-dir <根>` 贴三行码与退出码 0；`backups --json --data-dir <根>` 贴 `{"backups":3,"latest":"333333","codes":["111111","222222","333333"]}` 与退出码 0；空根 `backups --json --data-dir <空根>` 贴 `{"backups":0,"latest":"-","codes":[]}` 与退出码 0；`backups --json=1 --data-dir <根>` 贴退出码 2、stdout 0 字节；`backups --json --json --data-dir <根>`（重复开关）贴退出码 0 与同一行 JSON；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.67_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.67_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=40 pass=40 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
7. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.67`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b201.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改不带 `--json` 时 `backups` 的任何输出字节与退出码；不改其他子命令（`pull` / `unbundle` / `diff` / `pack` / `bundle` / `restore` / `prune` / `status` / `code`）的输出格式、参数与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现 `/home/<用户>/.` 这类家目录点目录绝对路径。

## 交付物

- `tools/sync.cpp` 的 `backups --json` 实现与 2 条新 selftest 断言（总数 40）；`VERSION` 0.3.67。
- `docs/verification/b201.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 上面第 6 条列的全部原始输出；
  - `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 6 次。前 10 分钟先建 `docs/verification/b201.md` 骨架，第 8 次 Bash 之前必须改过 `tools/sync.cpp`。

**第 10 分钟前先建 `docs/verification/b201.md` 骨架**（节标题 + 口径写满），
再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
