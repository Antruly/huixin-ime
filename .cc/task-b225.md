# 任务：b225——huixin-sync diff/bundle --from-backup 支持 --verify：对照/导出前校验快照配对码（task-b225，Closes #1052）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b224 给 `pull --from-backup` 与 `unbundle --from-backup` 加了 `--verify`，同属 `--from-backup` 的 `diff`、`bundle` 仍然「不校验快照码」：快照目录里的表被改动、或目录名与内容不符时，`diff` 会照原样报差异、`bundle` 会照原样导出成一个能过 `code` 校验的包。本单让这两个子命令也接受 `--verify`：输出/写文件前用与 b224 相同的 `verifyBackupTables` 重算配对码，不一致退 3、stdout 零字节、不写盘；不带 `--verify` 时行为与输出逐字节不变。

## 已核实事实

- `origin/main` = `103fb60`（b224 已合），`VERSION` = `0.3.90`（开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.91`），`tools/sync.cpp` 共 8313 行，`grep -c 'harness.check(' tools/sync.cpp` = 116。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 56–57 行是 `bundle` 的用法与说明，第 62–63 行是 `diff` 的用法与说明；两处说明都含「不校验快照码」字样。第 58–61 行 `pull`、`unbundle` 的 `--verify` 写法照抄即可。
  - `verifyBackupTables` 第 442 行：`int verifyBackupTables(const std::filesystem::path &backupPath, const std::string &code, std::ostream &err)`；按 `weights.tsv`、`userdict.txt`、`typos.tsv` 顺序对存在的表 `readAll` 拼 `material`（一份都不存在时返回 `kExitOk`），`digestOf(material).code != code` 时 `err << "配对码不匹配\n"` 并返回 `kExitMismatch`（3）。`pull` 的调用在 829 行、`unbundle` 的调用在 1362 行，都放在存在性检查与读表之后、备份/导入之前。
  - `runBundleFromBackup` 第 949 行，签名 `int runBundleFromBackup(const std::string &file, const std::string &backupCode, const std::string &dataDir, bool hasDataDir, bool json, bool latest, std::ostream &out, std::ostream &err)`；解析 `latest` 取码、校验目录存在、检查三份表至少一份存在、读表、组装 `content`，然后 `writeFileAtomic(file, content, err)` 再 `loadExport` 算摘要并输出（JSON 含 `"from_backup"` 键，文本含 `from_backup=`）。
  - `runBundleCommand` 第 1068 行；`haveFromBackup` 分派块在 1122 行（`if (haveFromBackup) return runBundleFromBackup(file, fromBackup, dataDir, haveDataDir, json, fromBackup == "latest", out, err);`）。
  - `runDiffFromBackup` 第 1844 行，签名 `int runDiffFromBackup(const std::string &backupCode, const std::string &dataDir, bool hasDataDir, bool list, bool json, std::ostream &out, std::ostream &err)`；解析 `latest`、目录检查、三份表存在性检查、读表、`filterSectionLines` 后调 `runDiffContent(root, true, sections, sections.weights, list, json, out, err)`。
  - `runDiffCommand` 第 1918 行；`haveFromBackup` 分派块在 1990 行（`if (haveFromBackup) { ... return runDiffFromBackup(fromBackup, dataDir, haveDataDir, list, json, out, err); }`）。
  - `--selftest` 现有 116 条断言（`badArgSets` 在 7068 行是 `pull` 的、7388 行是 `unbundle` 的；新断言夹具可仿照 7650–7980 行的 b224 段），末行打印 `total=` 在 7982 行。
- `docs/verification/b224.md` 记录：`./build/huixin-sync --selftest` 末行 `total=116 pass=116 fail=0`；`scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`build/huixin-ime_0.3.90_amd64.deb`。

## 要做

1. `usage()` 第 56–57 行 `bundle` 与第 62–63 行 `diff` 的用法行加 `[--verify]`，说明写清：仅快照模式有效，输出/写文件前按快照内三份表重算配对码并与目录名比较，不一致退 3、不写盘。其余子命令用法不动。
2. `runBundleCommand` 与 `runDiffCommand` 解析 `--verify`（布尔开关，无参数）；不带 `--from-backup` 时出现 `--verify`，`usage(err)` 并返回 `kExitUsage`（2）、stdout 零字节（`bundle <文件> --verify`、`diff <文件> --code <6位> --verify` 都算）。把 `verify` 传给 `runBundleFromBackup` / `runDiffFromBackup`：两个签名各加 `bool verify`，位置紧挨 `json` 之后（`runBundleFromBackup(..., bool json, bool latest, bool verify, ...)`、`runDiffFromBackup(..., bool list, bool json, bool verify, ...)`）。
3. 两个快照函数：在快照解析（含 `latest` 取码）、目录与表存在性检查、读取三份表之后，**输出/写文件之前**，若 `verify` 为 true 则调用 `verifyBackupTables(backupPath, code, err)`；返回值非 `kExitOk` 时直接返回该值（3），stdout 零字节，`bundle` 不得调用 `writeFileAtomic`、不得创建或覆盖输出文件，不建任何目录、不改任何文件；一致时继续原有流程，输出与不带 `--verify` 逐字节相同。
4. 保持无 `--verify` 时全部路径与输出逐字节不变（b224 的既有 116 条断言原样全绿）。
5. `--selftest` 116 → 120 条（夹具放 `work` 下独立子目录），新增 4 条断言：
   ① `diff --from-backup <码> --verify` 在一致快照上 rc=0，与不带 `--verify` 的文本输出和 `--json` 输出逐字节相同；
   ② 造一份一致快照后改动其 `weights.tsv` 一个字节，跑 `diff --from-backup <码> --verify`：rc=3、stdout 空、stderr `配对码不匹配\n`，数据根与快照目录树的文件清单与逐文件字节前后完全一致；
   ③ 改动快照内 `userdict.txt` 后跑 `bundle <out> --from-backup latest --verify --json`：同样 rc=3、stdout 空、stderr `配对码不匹配\n`，`<out>` 文件不存在，数据根与快照树前后逐字节一致；
   ④ `bundle <out> --from-backup <码> --verify` 在一致快照上 rc=0、stdout 与不带 `--verify` 相同，生成的 `<out>` 文件字节与不带 `--verify` 的另一次产物相同；文件模式 `diff <文件> --code <码> --verify`、`bundle <文件> --verify` 均 rc=2、stdout 空、stderr 非空。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b225.md` 之外的文件；不改不带 `--from-backup` 或 `--verify` 时的行为与输出；不改 `pull`/`unbundle`/`restore`/`verify`/`backup`/`backups`/`prune`/`status`/`pack`/`code` 等子命令行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`runBundleCommand`/`runDiffCommand` 的 `--verify` 解析与不带 `--from-backup` 时拒收、`runBundleFromBackup`/`runDiffFromBackup` 的校验调用、4 条新 `--selftest` 断言（总数 116 → 120）。
- `VERSION` 第三位 +1（`0.3.90` → `0.3.91`，开工现读）。
- `docs/verification/b225.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b225.md`）；
  - `cat VERSION` → `0.3.91`；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=120 pass=120 fail=0`；
  - `./build/huixin-sync --help` 里 `bundle`、`diff` 各两行（含 `--verify` 语义）；
  - 真 CLI 演示（`mktemp -d` 造数据根与快照）：一致快照上 `diff --from-backup <码> --verify` 与不带 `--verify` 的 stdout 逐字节相同；改快照 `weights.tsv` 一字节后 `diff --from-backup <码> --verify` rc=3、stdout 0 字节、stderr `配对码不匹配\n`、`find` 清单与 sha256 前后一致；改 `userdict.txt` 后 `bundle <out> --from-backup latest --verify --json` rc=3、stdout 0 字节、输出文件不存在；一致快照上 `bundle <out> --from-backup <码> --verify` rc=0 且产物与不带 `--verify` 逐字节相同；文件模式 `diff`/`bundle` 加 `--verify` rc=2；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.91_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.91_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=120 pass=120 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.91)`；
  - `./build/huixin-sync --version` → `huixin-sync 0.3.91`；`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1052 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b225.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
