# 任务：b226——pack --from-backup <配对码>|latest 从快照导出权重文件（task-b226，Closes #1055）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b218–b225 让 `bundle`/`pull`/`unbundle`/`diff` 都能用 `--from-backup <配对码>|latest` 直接读快照，`pack` 仍只能从当前数据根导出权重文件。本单给 `pack` 加同口径的快照模式：从快照内 `weights.tsv` 导出只含权重的 `# huixin-weights v1` 文件并给出配对码与摘要，支持 `--verify`（与 b224/b225 相同的 `verifyBackupTables`），不带 `--from-backup` 时行为与输出逐字节不变。

## 已核实事实

- `origin/main` = `70b519a`（b225 已合），`VERSION` = `0.3.91`（开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.92`），`tools/sync.cpp` 共 8569 行，`grep -c 'harness.check(' tools/sync.cpp` = 120。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 54–55 行是 `pack` 的用法与说明（当前无 `--from-backup`、无 `--verify`）；第 56–57 行 `bundle` 是加了 `--from-backup`/`--verify` 后的写法，可照抄。
  - `runPack` 第 643 行：`int runPack(const std::string &file, const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`；用 `GlobalLearner` 取 `body = learner.dump()`，拼 `std::string(kWeightsHeader) + "\n" + body`，`writeFileAtomic(file, content, err)`，再 `loadExport(file, ...)` 得 `digestOf(raw)`；文本输出 `code=<码> sha256=<摘要> bytes=<字节> entries=<数据行数>\n`，JSON 输出 `{"code":"...","sha256":"...","bytes":N,"entries":M}\n`。
  - `pack` 命令分派在主函数第 8301–8338 行（`argc/argv` 直接解析，不经过 `runPackCommand`）：接受 `--data-dir <目录>`、`--data-dir=`、`--json`、一个位置参数文件；`runPack(file, dataDir, haveDataDir, json, std::cout, std::cerr)`。
  - `verifyBackupTables` 第 442 行：`int verifyBackupTables(const std::filesystem::path &backupPath, const std::string &code, std::ostream &err)`；按 `weights.tsv`、`userdict.txt`、`typos.tsv` 顺序拼存在的表，`digestOf(material).code != code` 时 `err << "配对码不匹配\n"` 并返回 `kExitMismatch`（3）。
  - `runBundleFromBackup` 第 949 行：快照模式样板。`if (!latest && !isSixDigits(backupCode))` → `usage(err)` 返回 2；`resolveRoot` 取根；`latest` 时 `collectSnapshots(root + "/learning/backups")` 取 `snapshots.front().code`，空则 `err << "没有可导出的快照: learning/backups\n"` 返回 1；目录不存在 `err << "备份不存在: learning/backups/<码>\n"` 返回 1；读取用 `readOptionalFile`；`if (verify) { verifyRc = verifyBackupTables(backupPath, code, err); if (verifyRc != kExitOk) return verifyRc; }` 放在写入/输出之前（第 1014 行）。
  - `filterSectionLines` 用于去掉头行与空行取数据行，`countDataLines` 数数据行；`bundle --from-backup` 文本末尾加 `from_backup=<码>`，JSON 末尾加 `"from_backup":"<码>"`（第 960–1035 行区间内可见）。
  - `--selftest` 现有 120 条断言，末条（120 号）结束于第 8234 行附近，`std::filesystem::remove_all(work, ec)` 在第 8236 行，末行 `total=` 打印在第 8238 行；pack 既有断言在 2886–2942 行（第 6、7 条）与 4422–4462 行（第 53、54 条）。
- `docs/verification/b225.md` 记录：`./build/huixin-sync --selftest` 末行 `total=120 pass=120 fail=0`；`scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`build/huixin-ime_0.3.91_amd64.deb`。

## 要做

1. `usage()` 第 54–55 行 `pack` 改成：
   `pack <导出文件> [--from-backup <配对码>|latest] [--json] [--data-dir <根>] [--verify]`；
   说明写清：从数据根导出权重并给出配对码与摘要；`--from-backup` 从指定快照或修改时间最新一份的 `weights.tsv` 导出权重；`--verify` 仅快照模式：写文件前按快照内三份表重算配对码并与目录名比较，不一致退 3、不写盘；`--json` 输出单行 JSON。其余子命令用法不动。
2. `pack` 分派（第 8301 行起）解析 `--from-backup <码>`、`--from-backup=<码>` 与 `--verify`（布尔开关，无参数）。`--from-backup` 的值为 `latest` 或 6 位数字，否则 `usage(err)` 退 2、stdout 零字节；不带 `--from-backup` 时出现 `--verify`（`pack <文件> --verify`、`pack <文件> --json --verify`）同样 `usage(err)` 退 2、stdout 零字节。其余非法参数行为不变（`pack`、多位置参数、未知 `-` 参数均仍是 2）。
3. 新增 `runPackFromBackup`（放 `runPack` 之后），签名与 `runBundleFromBackup` 同风格：`int runPackFromBackup(const std::string &file, const std::string &backupCode, const std::string &dataDir, bool hasDataDir, bool json, bool latest, bool verify, std::ostream &out, std::ostream &err)`；流程照 `runBundleFromBackup`：
   - 码格式检查、`resolveRoot`、`latest` 取码（无快照退 1）、`backupPath` 存在性检查（不存在的报错文案与 `runBundleFromBackup` 一致，退 1）；
   - 快照内 **必须有 `weights.tsv`**：不存在时 `err << "快照里没有 weights.tsv: learning/backups/<码>\n"` 退 1、不创建/覆盖输出文件；存在则用 `readOptionalFile` 读取；
   - `verify` 为 true 时、写文件前调用 `verifyBackupTables(backupPath, code, err)`，非 `kExitOk` 直接返回该值（3），stdout 零字节，不调用 `writeFileAtomic`、不建目录、不改任何文件（数据根与快照树前后逐字节不变）；
   - 用 `filterSectionLines(weightsRaw)` 取数据行 `body`，`content = std::string(kWeightsHeader) + "\n" + body`，`writeFileAtomic(file, content, err)`，再 `loadExport(file, raw, readBody, reason, {kWeightsHeader})` 算 `digestOf(raw)`；
   - 输出：文件模式与现有一致；快照模式在末尾附加来源——文本 `code=<码> sha256=<摘要> bytes=<字节> entries=<countDataLines(readBody)> from_backup=<码>\n`，JSON `{"code":"...","sha256":"...","bytes":N,"entries":M,"from_backup":"<码>"}\n`（键顺序固定，`from_backup` 最后）。
   - 读取 `/root/learning/weights.tsv` 与快照内表的格式（头行 `# huixin-weights v1`）保持与现有 `pack`/`bundle` 一致，不改 `writeFileAtomic` 行为。
4. 保持不带 `--from-backup` 时 `pack` 的全部路径与输出逐字节不变（既有断言原样全绿；不改 `runPack` 的输出格式）。
5. `--selftest` 120 → 124 条（夹具放 `work` 下独立子目录），新增 4 条断言：
   ① 造一致快照（含 weights/userdict/typos，另造与快照不同的当前数据根），跑 `pack <out> --from-backup <码> --data-dir <根>` 与 `--json`：rc=0、stderr 空、文本为 `code=... sha256=... bytes=... entries=... from_backup=<码>` 单行且 `entries` 等于快照 weights 数据行数、JSON 五键顺序正确（`from_backup` 最后）、生成文件头行为 `# huixin-weights v1` 且 `code <文件>` 与输出 `code=` 一致；
   ② 改动快照内 `weights.tsv` 一字节后跑 `pack <out> --from-backup <码> --verify --data-dir <根>`：rc=3、stdout 空、stderr `配对码不匹配\n`、`<out>` 不存在、数据根与快照目录树（文件清单与逐文件字节）前后完全一致；
   ③ `pack <out> --from-backup latest --verify --json` 在一致快照（备份目录含两份，改时间戳确定最新一份，最新一份 weights 内容可辨认）上 rc=0、输出与不带 `--verify` 逐字节相同；再改最新快照内 `userdict.txt` 一字节后同命令 rc=3、stdout 空、stderr `配对码不匹配\n`、`<out>` 不存在；
   ④ 错误分支：快照目录内删掉 `weights.tsv` 后 `pack <out> --from-backup <码>` rc=1、stdout 空、stderr 非空、`<out>` 不存在；`pack <out> --from-backup 12345`、`pack <out> --from-backup`（缺值）、`pack <out> --verify`（文件模式带 `--verify`）均 rc=2、stdout 空、stderr 非空；合法快照但文件模式不带 `--from-backup` 的 `pack` 仍与改造前一致（输出不含 `from_backup=`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b226.md` 之外的文件；不改不带 `--from-backup` 时的 `pack` 行为；不改 `bundle`/`pull`/`unbundle`/`diff`/`restore`/`verify`/`backup`/`backups`/`prune`/`status`/`code` 等子命令行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`pack` 分派参数解析与文件模式 `--verify` 拒收、`runPackFromBackup` 实现、4 条新 `--selftest` 断言（总数 120 → 124）。
- `VERSION` 第三位 +1（`0.3.91` → `0.3.92`，开工现读）。
- `docs/verification/b226.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b226.md`）；
  - `cat VERSION` → `0.3.92`；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=124 pass=124 fail=0`；
  - `./build/huixin-sync --help` 里 `pack` 两行（含 `--from-backup` 与 `--verify` 语义）；
  - 真 CLI 演示（`mktemp -d` 造数据根与快照）：一致快照上 `pack <out> --from-backup <码>` 的文本与 `--json` 输出、生成文件头行与 `code <out>` 一致；改快照 `weights.tsv` 一字节后 `pack <out> --from-backup <码> --verify` rc=3、stdout 0 字节、stderr `配对码不匹配\n`、`out_exists=no`、`find` 清单与 sha256 前后一致；`pack <out> --from-backup latest --verify` 一致快照 rc=0 且与不带 `--verify` 逐字节相同、改 `userdict.txt` 后 rc=3；快照缺 `weights.tsv` rc=1；非法码与文件模式带 `--verify` rc=2；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.92_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.92_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=124 pass=124 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.92)`；
  - `./build/huixin-sync --version` → `huixin-sync 0.3.92`；`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1055 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b226.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
