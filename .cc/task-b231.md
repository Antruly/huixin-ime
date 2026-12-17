# 任务：b231——restore --backup 配 --keep <N>（task-b231，Closes #1070）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync restore --backup` 每次还原前都会给当前学习表打一份安全快照，反复还原/回滚会让 `learning/backups/` 无限堆积。b230 已给 `backup` 加了 `--keep <N>`，本单给 `restore --backup` 补同一个开关：还原成功且已打出新备份后，按现有 `prune` 同规则只留最近 N 份。不带 `--keep` 时行为与输出逐字节不变。

## 已核实事实

- `origin/main` = `c5771f0`（b230 已合，`VERSION=0.3.96`，`./build/huixin-sync --selftest` 为 `total=140 pass=140 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（应为 `0.3.97`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 144）。
- `tools/sync.cpp`（`origin/main` 行号；动手前按函数名/文案 grep 复核）：
  - 第 37–40 行退出码常量：`kExitOk=0`、`kExitFail=1`、`kExitUsage=2`、`kExitMismatch=3`。
  - `usage()` 第 69–70 行是 `restore` 两行说明，现为 `restore [<配对码> | --latest] [--json] [--dry-run] [--verify] [--backup] [--exact] [--data-dir <根>]` 与「把该快照里的学习表原样复制回数据根；…」。
  - `runRestore` 定义在第 2451 行：`int runRestore(const std::string &code, const std::string &dataDir, bool hasDataDir, bool dryRun, bool verify, bool backup, bool exact, bool json, std::ostream &out, std::ostream &err)`。函数内约第 2500–2528 行是 `--backup` 打快照逻辑（`backupCode` 初值 `"-"`，`files > 0` 时算码并 `backupLearningTables`）；约第 2595–2611 行是输出块——JSON 现有键顺序 `code,files,dry_run[,backup][,removed]`，文本 `restored=learning/backups/<码> files=<N>[ backup=<码>][ removed=<M>]`（注意 `"removed"`/`removed=` 是 `--exact` 删掉的多余学习表份数，不是快照数）。
  - `pruneBackups` 前向声明在第 2263 行、定义在第 2375 行：`int pruneBackups(const std::filesystem::path &backupsDir, int keep, bool dryRun, std::size_t &kept, std::vector<std::string> &removed, std::ostream &err)`；只扫 6 位数字目录，按 `last_write_time` 降序、同时间码升序保留前 `keep` 份，`kept` 返回保留份数、`removed` 返回被删码（已排序）。`runBackup` 在第 2310 行、`runPrune` 在第 2868 行都用它。
  - `runRestoreLatest` 定义在第 2619 行，第 2633 行调 `runRestore(snapshots.front().code, ...)`。
  - `main` 的 `restore` 分派在第 9896–9955 行（解析 `--dry-run`/`--verify`/`--backup`/`--exact`/`--json`/`--latest`/`--data-dir`，第 9948 行调 `runRestoreLatest`、第 9952 行调 `runRestore`）；`backup` 分派第 9801–9865 行已有现成的 `--keep` 解析（`--keep <N>` 与 `--keep=<N>`、纯十进制、≥1、≤2147483647、缺值/非法/任何一次非法退 2、合法重复以最后一次为准、`keep > 0 && dryRun` 退 2）可照抄，不要改 `backup` 的行为。
  - 既有 `runRestore` 调用点 32 处、`runRestoreLatest` 7 处（其中多数在 `--selftest` 内）。**建议把 `int keep = 0` 追加在 `err` 之后作默认参数**，这样 32 处既有调用不必逐个改；`runRestoreLatest` 同样可在 `err` 后加 `int keep = 0`，内部转调 `runRestore` 时显式透传。`--selftest` 现有断言在 `selftest()` 里，末尾清理 `std::filesystem::remove_all(work, ec);` 在第 9709 行，新断言追加在它之前（参考第 6350–6450 行附近 restore `--backup`/`--exact` 夹具写法）。
- `scripts/check-cli-selftest.sh` 会跑 `huixin-sync --selftest` 与 `--version`，现为 `total=36 pass=36 fail=0`（sync 行为 `pass=144 fail=0`）；`scripts/check-deb.sh` 现为 `total=39 pass=39 fail=0`。

## 要做

1. `usage()` 第 69–70 行：用法行改为 `restore [<配对码> | --latest] [--json] [--dry-run] [--verify] [--backup] [--exact] [--keep <N>] [--data-dir <根>]`，说明补「--keep 仅与 --backup 同用：还原前打完备份后只留最近 N 份（含新备份）」。其它子命令用法不动。
2. `runRestore`（与 `runRestoreLatest`）加 `int keep = 0` 参数（放 `err` 之后）：函数内不改既有输出路径的语义；成功还原（三份表复制完成、`--exact` 清理完成）之后，若 `backup && keep > 0 && !dryRun && backupCode != "-"`，对 `rootPath / "learning" / "backups"` 调 `pruneBackups(..., keep, false, kept, removed, err)`；`pruneBackups` 返回非 `kExitOk` 时退 1 并在 stderr 报错（沿用其已有报错文案）。裁剪只动 6 位数字快照目录，源快照也参与排序，可能被删（`--keep 1` 时只留刚打的新备份）。
3. 输出：仅在 `backup && keep > 0` 时追加——文本在原行末追加 ` kept=<kept> pruned=<removed.size()>`（保持单行，位于 `backup=` 与可选 `removed=` 之后）；JSON 在右花括号前追加 `,"keep":<N>,"kept":<kept>,"pruned":<removed.size()>`（放在可选 `"removed"` 之后；既有键名与顺序都不动，`--exact` 的 `"removed"` 保持原义）。不带 `--keep` 时文本与 JSON 逐字节不变。失败路径（快照不存在退 1、`--verify` 不匹配退 3、读写失败退 1）保持原退出码、stdout 零字节且不做裁剪。
4. `main` 的 `restore` 分派：解析 `--keep <N>` 与 `--keep=<N>`，规则与 `backup` 的 `--keep` 完全一致（纯十进制、≥1、≤2147483647，缺值/非法/重复任一次非法退 2，合法重复以最后一次为准）；`--keep` 不带 `--backup` 退 2；`--backup --dry-run --keep N` 退 2；所有用法错误 stdout 零字节、不写盘。`restore <码>` 与 `restore --latest` 两条路径都透传 `keep`；可与 `--verify`、`--exact`、`--json` 自由组合。
5. `--selftest` 在现读基数上 +4 条（现为 140 → 144），夹具放 `work` 下独立子目录，用 `last_write_time` 设好快照目录时间，断言必须真增 4 条 PASS：
   ① 夹具：造 3 份旧快照（含目标快照，目标为其中修改时间最新）+ 与目标不同的当前三表，调 `runRestore(目标码, root, true, false, false, true, false, false, out, err, 2)`：退 0、stderr 空、文本恰为 `restored=learning/backups/<目标码> files=3 backup=<新备份码> kept=2 pruned=2\n`，`learning/backups/` 恰剩新备份码与目标码两份、最旧两份目录已删，三份学习表与目标快照逐字节相同；另核非 6 位目录（如 `notes`）未被删；
   ② 同型新根 `runRestore(..., backup=true, json=true, keep=2)`：单行 JSON 含 `"backup":"<新备份码>","keep":2,"kept":2,"pruned":2` 且原有 `code`/`files`/`dry_run`/`backup` 键与顺序不变；另对同根调 `keep=0`（`backup=true`）输出与改前格式逐字节相同且不含 `keep`/`kept`/`pruned` 字样；
   ③ 参数面（`main` 分派真 CLI 或等价断言）：`restore <码> --keep 2`（无 `--backup`）、`restore --latest --backup --keep 0`、`--keep=-1`、`--keep abc`、`--keep` 缺值、`restore --latest --backup --dry-run --keep 2`，均退 2、stdout 零字节、`snapshotRoot(root)` 前后相等；
   ④ `restore --latest --backup --keep 1` 退 0、`learning/backups/` 恰剩 1 份且等于新备份码、三表已还原成目标内容；另 `restore <码> --backup --exact --keep 2`（文本与 `--json` 各一条）：文本同时含 `removed=<n>` 与 `kept=`/`pruned=`，JSON 同时含原 `"removed":<n>` 数字键与 `"pruned":<n>` 数字键，两键互不覆盖。既有 140 条断言保持 PASS。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b231.md` 之外的文件；不改 `backup`/`prune`/`verify`/`pull`/`unbundle` 等其它子命令行为与输出；不改 `restore` 不带 `--keep` 时的输出与退出码；不改 `--data-dir` 解析与错误文案；不改 `pruneBackups` 排序规则。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`runRestore`/`runRestoreLatest` 签名与裁剪调用、输出追加键、`main` 分派 `--keep` 解析、4 条新 `--selftest` 断言（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.96` → `0.3.97`）。
- `docs/verification/b231.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b231.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version`（两处一致）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `restore` 两行（含 `--keep` 说明）；
  - 真 CLI 演示（`mktemp -d` 造数据根、三份表，先造 3 份旧快照并 `touch -d` 设递增旧时间，目标快照为其中最新）：`restore <目标码> --backup --keep 2 --data-dir <根>` 的文本输出原文（含 `kept=2 pruned=2`）与 `ls learning/backups` 剩 2 份含新备份码；同型新根 `restore --latest --backup --keep 2 --json` 单行 JSON 含 `keep`/`kept`/`pruned` 与原有键；不带 `--keep` 的 `restore --backup` 输出与原格式一致；`restore <码> --keep 2`、`restore --latest --backup --keep 0`、`--keep=-1`、`--keep abc`、`--keep` 缺值、`restore --latest --backup --dry-run --keep 2` 分别贴退出码与 stdout 零字节（`wc -c`）及快照树不变；`restore --latest --backup --keep 1` 后只剩 1 份且为新备份码；`--backup --exact --keep 2` 的文本与 JSON 各贴一次（`removed` 与 `pruned` 并存）；`--verify` 不匹配退 3 时快照数不变；`sha256sum`/`find` 清单证明三份学习表只读；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)`、`PASS huixin-sync --version (huixin-sync <新版本>)`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1070 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b231.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
