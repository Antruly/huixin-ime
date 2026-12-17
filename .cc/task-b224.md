# 任务：b224——huixin-sync pull/unbundle --from-backup 支持 --verify：导入前校验快照配对码（task-b224，Closes #1049）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`pull --from-backup` 与 `unbundle --from-backup` 目前对快照码不做校验（用法里写着「不校验快照码」）。快照目录内容被改动、目录名与内容不符时也会照样导入。本单让两种快照模式接受 `--verify`：导入前按快照内三份表原始字节重算配对码（与 `verify` 子命令同口径），与目录名不匹配时退 3、stdout 零字节、不写盘。不带 `--verify` 时行为与输出逐字节不变。

## 已核实事实

- `origin/main` = `735d64f`（b223 已合），`VERSION` = `0.3.89`（开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.90`），`tools/sync.cpp` 共 8028 行，`grep -c 'harness.check(' tools/sync.cpp` = 112。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 58–61 行是 `pull`、`unbundle` 的用法与说明行，两处说明都含「不校验快照码」字样。
  - `backupCurrentTables` 第 402 行：`int backupCurrentTables(const std::string &root, bool backup, const std::string &sourceCode, std::string &backupCode, std::ostream &err)`，`pull` 的调用在 796 行、`unbundle` 的调用在 1316 行（都在各自读表之后、`importWeights` 之前）。
  - `runPullFromBackup` 第 749 行，签名 `int runPullFromBackup(const std::string &backupCode, const std::string &dataDir, bool hasDataDir, bool backup, bool json, std::ostream &out, std::ostream &err)`；解析 `latest` 取码、校验目录与 `weights.tsv` 存在、读 `weightsRaw`，然后调用 `backupCurrentTables`（796 行）→ `importWeights`。
  - `runPullCommand` 第 824 行；`haveFromBackup` 分派块在 886–893 行：`if (haveFile || haveCode) { usage(err); return kExitUsage; }` 后校验码格式并调 `runPullFromBackup(fromBackup, dataDir, haveDataDir, backup, json, out, err)`。
  - `runUnbundleFromBackup` 第 1251 行，签名 `int runUnbundleFromBackup(const std::string &backupCode, const std::string &dataDir, bool hasDataDir, bool backup, bool json, std::ostream &out, std::ostream &err)`；解析 `latest`、检查目录与三份表至少一份存在、读三份原始文本、调用 `backupCurrentTables`（1316 行）→ `importWeights` + `appendUniqueLines`。
  - `runUnbundleCommand` 第 1368 行；`haveFromBackup` 分派块在 1430–1438 行，结构同上。
  - `runVerify` 第 2263 行：按 `weights.tsv`、`userdict.txt`、`typos.tsv` 顺序把存在的表用 `readAll()` 拼进 `material`，`recomputed = digestOf(material).code`，与目录名 `dirCode` 比较，不一致返回 `kExitMismatch`（3）。校验循环文件见 2301–2322 行。
  - `--selftest` 现有 112 条断言（最后一条是第 7648 行的 112 号「快捷式 --backup 无当前学习表时退 1 且不导入」，`harness.check(` 收尾在 7687 行附近，`total=` 打印在 7697 行）。`pull --from-backup` 的 `badArgSets` 在 7009 行，`unbundle --from-backup` 的 `badArgSets` 在 7329 行。
- `docs/verification/b223.md` 记录：`./build/huixin-sync --selftest` 末行 `total=112 pass=112 fail=0`；`scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`build/huixin-ime_0.3.89_amd64.deb`。

## 要做

1. `usage()` 第 58–61 行两处加 `[--verify]`，说明写清：快照模式下导入前按快照内三份表重算配对码并与目录名比较，不一致退 3、不写盘。其余子命令用法不动。
2. `runPullCommand` 与 `runUnbundleCommand` 解析 `--verify`（布尔开关，无参数）；文件模式（`haveFromBackup == false`）带 `--verify` 时 `usage(err)` 并返回 `kExitUsage`（2）、stdout 零字节。把 `verify` 传给 `runPullFromBackup` / `runUnbundleFromBackup`（签名各加 `bool verify`，位置紧挨 `backup` 之后）。
3. 两个快照函数：在快照解析（含 `latest` 取码）、目录与表存在性检查、读取快照表之后，**`backupCurrentTables` 调用之前**，若 `verify` 为 true 则重算配对码：
   - 表集合与顺序与 `runVerify` 一致：`learning/backups/<码>/` 下的 `weights.tsv`、`userdict.txt`、`typos.tsv`，存在的表按序拼接原始字节（用 `readAll`），一份都不存在不在此处报（沿用前面已有的缺表报错）；
   - `recomputed = digestOf(material).code`，与目录码 `<码>` 比较；不一致时 `err << "配对码不匹配\n"` 并返回 `kExitMismatch`（3），stdout 零字节，不调用 `backupCurrentTables`、不导入、不建任何目录、不改任何文件；
   - 一致时继续原有流程（`--backup` 时仍照 b223 先备份再导入，输出与 b223 相同）。
   - 不合入 `runVerify` 的 stdout 输出（`--verify` 是开关不是子命令），不新增任何 stdout 行。
4. 保持无 `--verify` 时全部路径与输出逐字节不变（b223 的既有断言原样全绿）。
5. `--selftest` 112 → 116 条（夹具放 `work` 下独立子目录），新增 4 条断言：
   ① `pull --from-backup <码> --verify` 与 `--from-backup <码>` 在一致快照上均 rc=0，文本与 `--json` 两种输出逐字节相同；
   ② 造一份一致快照后改动其 `weights.tsv` 一个字节，跑 `pull --from-backup <码> --verify --backup`：rc=3、stdout 空、stderr `配对码不匹配\n`、当前数据根与 `learning/backups` 目录树的文件清单与逐文件字节前后完全一致（不得新建备份目录、不得导入）；
   ③ 改动快照内 `userdict.txt` 后跑 `unbundle --from-backup latest --verify --json`：同样 rc=3、stdout 空、stderr `配对码不匹配\n`、当前根与备份树前后逐字节一致；
   ④ `unbundle --from-backup <码> --verify --backup --json` 在一致快照上 rc=0、输出与 b223 的 `--backup --json` 口径相同（含 `"backup"` 键），且文件模式 `pull <文件> --code <码> --verify`、`unbundle <文件> --code <码> --verify` 均 rc=2、stdout 空、stderr 非空。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b224.md` 之外的文件；不改不带 `--from-backup` 或 `--verify` 时的行为与输出；不改 `bundle`/`diff`/`restore`/`verify`/`backup`/`prune`/`status` 等其他子命令行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`runPullCommand`/`runUnbundleCommand` 的 `--verify` 解析与文件模式拒收、`runPullFromBackup`/`runUnbundleFromBackup` 的重算校验、4 条新 `--selftest` 断言（总数 112 → 116）。
- `VERSION` 第三位 +1（`0.3.89` → `0.3.90`，开工现读）。
- `docs/verification/b224.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b224.md`）；
  - `cat VERSION` → `0.3.90`；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=116 pass=116 fail=0`；
  - `./build/huixin-sync --help` 里 `pull`、`unbundle` 各两行（含 `--verify` 语义）；
  - 真 CLI 演示（`mktemp -d` 造数据根与快照）：一致快照上 `pull --from-backup <码> --verify` 与不带 `--verify` 的 stdout 逐字节相同；改快照 `weights.tsv` 一字节后 `pull --from-backup <码> --verify --backup` rc=3、stdout 0 字节、stderr `配对码不匹配\n`、`find` 清单前后一致；`unbundle --from-backup latest --verify` 同样 rc=3 且无写盘；`unbundle --from-backup <码> --verify --backup --json` rc=0 且含 `"backup"` 键；文件模式加 `--verify` rc=2；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.90_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.90_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=116 pass=116 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.90)`；
  - `./build/huixin-sync --version` → `huixin-sync 0.3.90`；`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1049 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b224.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
