# 任务：b230——backup --keep 只留最近 N 份（task-b230，Closes #1067）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync backup` 每次打快照都会在 `learning/backups/` 下新增一份，定时任务只能再调一次 `prune` 才能封顶。本单给 `backup` 加 `--keep <N>`：打完新快照后按现有 `prune` 同规则只留最近 N 份（刚打的那份修改时间最新，必留），其余删除；不带 `--keep` 的行为与输出逐字节不变。

## 已核实事实

- `origin/main` = `509b111`（b229 已合，`VERSION=0.3.95`，`./build/huixin-sync --selftest` 为 `total=136 pass=136 fail=0`；`--selftest` 末行打印在 `tools/sync.cpp:9425-9426`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（应为 `0.3.96`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 140）。
- `tools/sync.cpp`（`origin/main` 行号；动手前按函数名/文案 grep 复核）：
  - 第 37–40 行退出码常量：`kExitOk=0`、`kExitFail=1`、`kExitUsage=2`、`kExitMismatch=3`。
  - `usage()` 第 65–66 行是 `backup` 两行说明，现为 `backup [--json] [--dry-run] [--data-dir <根>]` 与「给当前三份学习表打一份快照到 learning/backups/<配对码>/；--dry-run 只预览不写盘；--json 输出单行 JSON」。
  - `runBackup` 定义在第 2264 行：`int runBackup(const std::string &dataDir, bool hasDataDir, bool json, bool dryRun, std::ostream &out, std::ostream &err)`。逻辑：读三份表拼 `material`、`digestOf(material).code`，`!dryRun` 时 `backupLearningTables(root, code, err)`；文本输出 `code=<码> files=<n> bytes=<n>\n`，JSON 非 dry-run 为 `{"code":"…","files":N,"bytes":M,"path":"learning/backups/<码>"}`、dry-run 为 `{"code":"…","files":N,"bytes":M,"dry_run":true}`（第 2290–2309 行附近）。
  - `runPrune` 在第 2798–2884 行：扫 `learning/backups/` 下 6 位数字目录，按 `last_write_time` 降序、同时间码升序排序，保留前 `keep` 份，其余 `remove_all`；文本先逐行 `removed=<码>` 再 `kept=<K> removed=<M>`，JSON 为 `{"keep":N,"kept":K,"removed":[...]}`。`prune` 的 `--keep` 解析在 `main` 第 9645–9695 行：同时接受 `--keep <N>` 与 `--keep=<N>`，逐位校验十进制、超 `2147483647` 或 `<1` 退 2，`--keep` 缺值退 2。
  - `runBackup` 既有调用点：selftest 第 4810、4835、4857、5063、5100、5122、5154、5161、5200、5241 行，`main` 的 `backup` 分派在第 9542–9543 行。
  - `main` 的 `backup` 分派在第 9516–9545 行：解析 `--json`、`--dry-run`、`--data-dir <根>` / `--data-dir=<根>`，其余参数一律 `usage(std::cerr); return kExitUsage;`（stdout 零字节），然后 `return runBackup(dataDir, haveDataDir, json, dryRun, std::cout, std::cerr);`。
  - `--selftest` 里 backup 相关既有断言是 65–68（第 5042–5168 行）：`runBackup(root, true, false, true, out, err)` 等，夹具用 `writeAll`、`readAll`、`digestOf`、`snapshotRoot(root)`，`harness.check(name, cond, detail)` 计数。新断言追加在第 136 条之后、`std::filesystem::remove_all(work, ec);`（第 9424 行）之前。
- `scripts/check-cli-selftest.sh` 会跑 `huixin-sync --selftest` 与 `--version`，末行应为 `total=36 pass=36 fail=0`（sync 行为 `pass=<新基数> fail=0`）。

## 要做

1. `usage()` 第 65–66 行：用法行改为 `backup [--json] [--dry-run] [--keep <N>] [--data-dir <根>]`，说明补「--keep 打完快照后只留最近 N 份（含新快照）」。其它子命令用法不动。
2. `runBackup` 加参数 `int keep`（`0` 表示未指定；建议放在 `dryRun` 之后、`out` 之前，全文件统一）。把 `runPrune` 里「扫快照 / 按修改时间降序同时间码升序排序 / 保留前 keep 份 / 删除其余」那段抽成可复用辅助函数（例如 `pruneBackups(const std::filesystem::path &backupsDir, int keep, bool dryRun, std::size_t &kept, std::vector<std::string> &removed, std::ostream &err)`，返回 `kExitOk`/`kExitFail`），`runPrune` 与新路径共用；`runPrune` 的文本/JSON 输出、退出码与既有行为必须逐字节不变。
3. `runBackup` 行为：校验（`keep > 0` 且 `dryRun` 非法组合由分派层挡住，见第 4 条）→ 照旧算码与打快照 → 若 `keep > 0`：在 `backupLearningTables` 成功后对 `learning/backups/` 跑裁剪，保留最近 `keep` 份（含新快照），删掉其余 6 位数字快照目录（只动 `learning/backups/` 下 6 位数字目录，不删非 6 位目录、不动三份学习表）。文本输出：先原样 `code=<码> files=<n> bytes=<n>\n`，再一行 `kept=<K> removed=<M>\n`；JSON：原有键与顺序不动，在右花括号前追加 `,"keep":N,"kept":K,"removed":M`。不带 `--keep`（`keep == 0`）时文本与 JSON 输出逐字节不变。快照失败路径（空根、没有可备份的表）仍退 1、stderr 非空、stdout 零字节、不删任何快照。裁剪中删除失败退 1 并在 stderr 报错。
4. `main` 的 `backup` 分派：解析 `--keep <N>` 与 `--keep=<N>`（逐位十进制、`≥1`、上限 `2147483647`，非法/缺值退 2 且 stdout 零字节；重复出现以最后一次为准，但任一次非法即退 2），`--keep` 与 `--dry-run` 同用退 2 且 stdout 零字节、不建目录不写盘。所有既有 `runBackup` 调用点补 `0`（保持原行为）。
5. `--selftest` 在现读基数上 +4 条（现为 136 → 140），夹具放 `work` 下独立子目录：
   ① 造 3 份旧快照（6 位码目录，目录内含一份 `weights.tsv`，用 `last_write_time` 设成递增的旧时间）+ 当前三份学习表，计算新码，调 `runBackup(root, true, false, false, 2, out, err)`：退 0、stderr 空、`learning/backups/` 下恰剩 2 份且包含新码与原最新旧码、最旧两份目录已被删，文本为 `code=<新码> files=3 bytes=<N>\nkept=2 removed=2\n`，三份学习表前后逐字节不变；
   ② 同型夹具（新根）用 `runBackup(..., json=true, keep=2, ...)`：单行 JSON 含 `"keep":2,"kept":2,"removed":2`，原有 `code`/`files`/`bytes`/`path` 与不带 `--keep` 的首次调用一致；另对同根调 `keep=0` 的 `runBackup` 输出与改前格式逐字节相同且不含 `keep`/`kept`/`removed` 键；
   ③ 参数面：`main` 分派真 CLI 或等价断言覆盖 `--keep 0`、`--keep=-1`、`--keep abc`、`--keep` 缺值，均退 2、stdout 零字节、快照树 `snapshotRoot(root)` 前后相等；
   ④ `--dry-run --keep 2` 退 2、stdout 零字节、不建 `learning/backups` 目录、快照树不变。selftest 断言须真的增加 4 条 PASS，既有 136 条保持 PASS。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b230.md` 之外的文件；不改 `prune` 的输出/行为；不改 `backup` 不带 `--keep` 时的输出与 `--dry-run` 语义；不改 `--data-dir` 解析与错误文案。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`runBackup` 签名与裁剪逻辑、`runPrune` 抽取复用、`main` 分派 `--keep` 解析、4 条新 `--selftest` 断言与既有调用点补参（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.95` → `0.3.96`）。
- `docs/verification/b230.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b230.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version`（两处一致）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `backup` 两行（含 `--keep` 说明）；
  - 真 CLI 演示（`mktemp -d` 造数据根，三份表，先造 3 份旧快照并 `touch -d` 设旧时间）：`backup --keep 2 --data-dir <根>` 的文本输出（`code=… files=3 bytes=…` 与 `kept=2 removed=2`）及 `ls learning/backups` 剩 2 份含新码；同型新根 `backup --keep 2 --json` 单行 JSON 含 `keep`/`kept`/`removed` 与原有键；不带 `--keep` 的 `backup` 输出与原格式一致；`--keep 0`、`--keep=-1`、`--keep abc`、`--keep` 缺值、`--dry-run --keep 2` 分别贴退出码与 stdout 零字节（`wc -c`）及快照树不变；空根 `backup --keep 2` 退 1、stderr 非空、stdout 零字节且不删快照；`sha256sum`/`find` 清单证明三份学习表只读；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)`、`PASS huixin-sync --version (huixin-sync <新版本>)`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1067 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b230.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
