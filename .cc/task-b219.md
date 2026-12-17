# 任务：b219——huixin-sync bundle --from-backup latest：取最新快照导出数据包（task-b219，Closes #1034）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`bundle --from-backup` 只认 6 位配对码，得先 `backups` 查码才能导出最新快照。`restore` 与 `verify` 都有 `--latest`，`bundle` 缺。本单让 `--from-backup` 也接受字面量 `latest`：按修改时间取最新一份快照导出，输出里的 `from_backup=` 写实际解析出的 6 位码。不带该开关时行为与输出逐字节不变。

## 已核实事实

- `origin/main` = `ce50cbd`（b218 已合），`VERSION` = `0.3.84`（开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.85`），`tools/sync.cpp` 共 6163 行。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 56–57 行是 `bundle` 两行：
    `  bundle <导出文件> [--from-backup <配对码>] [--json] [--data-dir <根>]`
    `                             从数据根导出权重、用户词库与敲错表；--from-backup 从指定快照导出而不是当前学习表；--json 输出单行 JSON`
  - `collectSnapshots` 第 1420 行起：扫 `backupsDir` 下 6 位数字目录，按 `last_write_time` 降序、同时间码字典序升序排好；`runRestoreLatest`（1516 行附近）与 `runVerify`（1530 行附近）都取 `snapshots.front().code` 当最新。
  - `runBundleFromBackup` 第 697 行：签名 `int runBundleFromBackup(const std::string &file, const std::string &backupCode, const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`；开头 `if (!isSixDigits(backupCode)) { usage(err); return kExitUsage; }` 直接拒 `latest`；后面 `resolveRoot` → `learning/backups/<码>/`，不存在报 `备份不存在: learning/backups/<码>` 退 1，三份表都没有报 `没有可导出的学习表: learning/backups/<码>` 退 1；输出文本末尾 ` from_backup=<backupCode>`，JSON 末尾 `,"from_backup":"<backupCode>"`（八键，第 792 行附近）。
  - `runBundleCommand` 第 806 行：`--from-backup` 与 `--from-backup=` 解析在第 827–838 行附近；第 854 行 `if (haveFromBackup && !isSixDigits(fromBackup)) { usage(err); return kExitUsage; }`；第 858–861 行调 `runBundleFromBackup(file, fromBackup, dataDir, haveDataDir, json, out, err)`。
  - `bundle` 自检现有 **92** 条断言（`grep -c 'harness.check(' tools/sync.cpp` = 92）；最后一条（92）在 5631 行起，`remove_all(work, ec)` 之后（5695 行）打印 `total=…`。新断言追加在 92 之后、`remove_all` 之前，总数为 92 → 96。
  - 既有断言 8、51 锁着不带 `--from-backup` 的 `bundle` 输出；89–92 锁着按码导出的行为，改完都必须仍绿。
- `docs/verification/b218.md` 记录：`./build/huixin-sync --selftest` 末行 `total=92 pass=92 fail=0`；`scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`build/huixin-ime_0.3.84_amd64.deb`。

## 要做

1. `usage()` 第 56 行 `bundle` 用法行改成：
   `  bundle <导出文件> [--from-backup <配对码>|latest] [--json] [--data-dir <根>]`
   第 57 行说明行在 `--from-backup 从指定快照导出而不是当前学习表；` 后面补 `latest 取修改时间最新一份快照；`，其余不动。
2. `runBundleCommand`：`--from-backup` 取值允许 6 位数字或字面量 `latest`（区分大小写，`LATEST`、`latestx` 等一律按非法取值走 `usage(err)` 退 2、stdout 零字节）；`--from-backup latest` 与 `--from-backup=latest` 两种写法都要认；缺值仍退 2。
3. 新增 `latest` 解析（可给 `runBundleFromBackup` 加 `bool latest` 参数，或在 `runBundleCommand` 里解析后传 6 位码；改签名须一次改齐全部调用点与断言）：
   - `latest` 时用 `collectSnapshots(resolveRoot(...) / "learning" / "backups")` 取 `snapshots.front().code`，规则与 `restore --latest` / `verify --latest` 完全一致（修改时间降序、同时间码字典序升序）。
   - 一个快照都没有：stderr 报 `没有可导出的快照: learning/backups`，退 `kExitFail`（1）、stdout 零字节、不创建输出文件；`learning/backups` 目录不存在同样处理。
   - 输出里的 `from_backup=`（文本与 JSON）写**解析后的 6 位码**，不得写 `latest`；其余字段、段顺序、错误文案与按码导出逐字节一致。
   - 仍只读快照目录三份表，不读不改当前数据根；`writeFileAtomic` 写盘语义不变。
4. `--selftest` 新增四条断言（夹具用 `work` 下独立子目录），总数 92 → 96：
   ① `bundle --from-backup latest` 文本导出：造两份快照（如 `111111` 与 `222222`，把后者目录 mtime 调得更新），当前数据根三份表写成另一版；rc=0、stderr 空、输出以 ` from_backup=222222\n` 结尾、包内只有最新快照内容、导出前后当前数据根 `snapshotRoot(root)` 相同；
   ② `bundle --from-backup=latest --json`：rc=0、stdout 单行、键序 `code`/`sha256`/`bytes`/`entries`/`weights`/`userdict`/`typos`/`from_backup`，`from_backup` 为解析后的 6 位码，`sha256`/`bytes` 与 `code <文件>` 一致；
   ③ 错误分支：无 `learning/backups` 目录（或空目录）时 `bundle <文件> --from-backup latest` rc=1、stdout 零字节、stderr 为 `没有可导出的快照: learning/backups\n`、目标文件不存在；`--from-backup LATEST` 与 `--from-backup latestx` 均 rc=2、stdout 零字节；
   ④ 只有 `weights.tsv` 的最新快照导出（`--from-backup latest`）后，用输出里的 6 位码 `unbundle --code <码> --data-dir <空根>` 还原，空根只有 `learning/weights.tsv`，`userdict.txt` 与 `learning/typos.tsv` 不存在（证明没有从当前数据根或旧快照泄漏）。
5. 新建 `docs/verification/b219.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。`## 3. 原始输出` 贴本分支真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b219.md`）；
   - `cat VERSION` → `0.3.85`；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=96 pass=96 fail=0`；
   - `./build/huixin-sync --help` 里 `bundle` 两行（含 `latest` 语义说明）；
   - 真 CLI 演示（`mktemp -d` 造数据根，写两份不同 mtime 的快照与当前根另一版三份表）：`bundle <文件> --from-backup latest`（rc=0、stdout 原文含 `from_backup=<实际码>`、`code <文件>` 配对码相同、`grep` 包内是最新快照内容不是旧快照也不是当前根）、`--from-backup=latest --json`（单行八键、`from_backup` 为 6 位码）、空快照目录（rc=1、stdout 0 字节、stderr 原文、目标文件不存在）、`--from-backup LATEST` / `--from-backup latestx` / 缺值（rc=2、stdout 0 字节）、最新快照只有 `weights.tsv` 时导出再 `unbundle --code <实际码>` 进空根（`ls` 只有 `learning/weights.tsv`）、不带 `--from-backup` 的 `bundle` 输出与口径不变；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.85_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.85_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=96 pass=96 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.85)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.85`；`git diff --check` 无输出。
6. `## 4. 结论` 逐条核对上面 1–5 与 #1034 验收条目，写清每条对应 §3 哪段输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b219.md` 之外的文件；不改不带 `--from-backup` 时的 `bundle` 行为与输出；不改按 6 位码导出的既有行为与输出；不改其他子命令行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`bundle` 分派对 `latest` 的解析与最新快照选择、4 条新 `--selftest` 断言。
- `VERSION` 第三位 +1（`0.3.84` → `0.3.85`，开工现读）。
- `docs/verification/b219.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `bundle --from-backup latest` 文本/JSON、`--from-backup=latest` 写法、空快照/非法值/缺值、最新快照只有 weights 导出再 `unbundle` 的原始输出（含退出码与 stdout 字节数）；
  - `huixin-sync --selftest` 末行 `total=96 pass=96 fail=0`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b219.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
