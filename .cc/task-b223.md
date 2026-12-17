# 任务：b223——huixin-sync pull/unbundle --from-backup 支持 --backup：导入前给当前学习表打快照（task-b223，Closes #1046）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`pull --from-backup` 与 `unbundle --from-backup` 目前与 `--backup` 互斥，想从快照导入前先给当前学习表留一份快照，只能手动先跑 `backup`。本单让两种快照模式也接受 `--backup`：导入前把当前数据根的三份学习表打一份快照，新码取自当前三份表原始字节（与 `backup` / `restore --backup` 同口径），而不是源快照码，避免把源快照目录覆盖掉。不带 `--backup` 时行为与输出逐字节不变。

## 已核实事实

- `origin/main` = `0d725c6`（b222 已合），`VERSION` = `0.3.88`（开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.89`），`tools/sync.cpp` 共 7726 行，`grep -c 'harness.check(' tools/sync.cpp` = 108。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 58–61 行是 `pull`、`unbundle` 的用法与说明行，两处说明都含「不能与 --backup 同用」字样。
  - `runPullCommand` 第 770 行；第 829–831 行当前是 `if (haveFromBackup) { if (haveFile || haveCode || backup) { usage(err); return kExitUsage; }`，随后 `return runPullFromBackup(fromBackup, dataDir, haveDataDir, json, out, err);`。
  - `runPullFromBackup` 第 707 行，签名 `int runPullFromBackup(const std::string &backupCode, const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`；解析码/取 `latest` 后校验目录与 `weights.tsv` 存在，读 `weightsRaw`、`filterSectionLines`、`importWeights`，输出文本 `added=… merged=… bad=…` 或单行 JSON 三键。
  - `runUnbundleCommand` 第 1301 行；第 1360–1362 行是同样的 `if (haveFromBackup) { if (haveFile || haveCode || backup) { usage(err); return kExitUsage; }`，随后 `return runUnbundleFromBackup(fromBackup, dataDir, haveDataDir, json, out, err);`。
  - `runUnbundleFromBackup` 第 1197 行，签名 `int runUnbundleFromBackup(const std::string &backupCode, const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`；校验目录与三份表，读三份原始文本、`filterSectionLines`、`importWeights` + `appendUniqueLines`，输出文本 `weights_added=… weights_merged=… weights_bad=… userdict_added=… typos_added=…` 或单行 JSON 五键。
  - 文件模式 `runPull` 第 399 行、`runUnbundle` 第 1124 行：已有 `backup` 参数，成功输出后追加 `backup=learning/backups/<code>` 行或 JSON 键 `"backup":"learning/backups/<code>"`（顺序在既有键之后）。
  - `backupLearningTables` 第 359 行：`int backupLearningTables(const std::string &root, const std::string &code, std::ostream &err)`，建 `root/learning/backups/<code>/` 并把存在的 `learning/weights.tsv`、`userdict.txt`、`learning/typos.tsv` 复制进去（覆盖同名）。
  - 新码取法参考 `runBackup` 第 1877 行：按 `learning/weights.tsv`、`userdict.txt`、`learning/typos.tsv` 顺序拼接三份表原始字节 `material`，`code = digestOf(material).code`；`files == 0` 时 `err << "没有可备份的学习表: " << root << '\n'` 退 1（第 1904 行）；`runRestore` 第 2079 行 `--backup` 同样用 `digestOf(material).code` 现算新码后再 `backupLearningTables`。
  - `--selftest` 现有 108 条断言；pull 错误分支在第 6942–6951 行 `badArgSets` 里含 `{"--from-backup", "latest", "--backup", "--data-dir", errRoot}`（第 6951 行），unbundle 同款在第 7264–7272 行（第 7272 行）；最后一条断言结束后 `std::filesystem::remove_all(work, ec)` 在 7394 行，`total=…` 打印在 7395 行。夹具根均在 `work` 下。
- `docs/verification/b222.md` 记录：`./build/huixin-sync --selftest` 末行 `total=108 pass=108 fail=0`；`scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`build/huixin-ime_0.3.88_amd64.deb`。

## 要做

1. `usage()` 第 58–61 行两处说明去掉「不能与 --backup 同用」，改为写清快照模式下 `--backup` 的语义（例如「--backup 导入前先给当前学习表打一份快照（新码取当前表，不写源快照），输出 backup= 行/键」）。其余子命令用法不动。
2. `runPullCommand` 第 829–831 行与 `runUnbundleCommand` 第 1360–1362 行：`haveFromBackup` 模式下不再因 `backup` 报 `usage`，只保留与 `haveFile`/`haveCode` 的互斥；把 `backup` 传给 `runPullFromBackup` / `runUnbundleFromBackup`（签名各加一个 `bool backup` 参数）。
3. 两个快照函数在**快照解析且可读之后、调用 `importWeights` 之前**做备份：
   - `backup` 为 true 时，按 `learning/weights.tsv`、`userdict.txt`、`learning/typos.tsv` 顺序拼接当前数据根三份表的原始字节（不存在的表按空串、不计文件数），照 `runBackup` 同口径算 `newCode = digestOf(material).code`；
   - 当前数据根三份表一份都不存在时，`err << "没有可备份的学习表: " << root << '\n'` 退 1、stdout 零字节、不导入、不建目录；
   - 存在时调 `backupLearningTables(root, newCode, err)`，失败退 1、stdout 零字节、不导入；
   - 不得写源快照目录：`newCode` 与源快照码不同时只写 `learning/backups/<newCode>/`；即使相同也不得改动源快照里的文件内容。
4. 输出：`backup` 为 true 时，文本成功行后追加 `backup=learning/backups/<newCode>`，JSON 在既有键后追加 `"backup":"learning/backups/<newCode>"`；`backup` 为 false 时不增删任何字符（b222 的既有断言必须原样全绿）。
5. `--selftest` 108 → 112 条断言（夹具放 `work` 下独立子目录）：
   ① 把第 6951、7272 两行从 `badArgSets` 移除（`--from-backup latest --backup` 现在是合法组合），并补测试覆盖其成功路径；
   ② 新增 pull `--from-backup <码> --backup` 文本与 JSON：rc=0、文本多一行 `backup=learning/backups/<新码>`、JSON 末键 `"backup":"learning/backups/<新码>"`，`<新码>` 等于按当前表原始字节现算的 `digestOf(material).code`；`learning/backups/<新码>/` 下三份表逐字节等于导入前的当前表；源快照目录三份表跑前后逐字节不变；
   ③ 新增 unbundle `--from-backup latest --backup --json`：rc=0、五键后追加 `backup` 键、备份目录内容与导入前当前表逐字节相同、源快照目录跑前后逐字节不变（含新码与源快照码不同与相同两种夹具各一）；
   ④ 无当前学习表（只有 `learning/backups/<码>/...`、当前根没有任何学习表）时 `pull --from-backup <码> --backup` 与 `unbundle --from-backup <码> --backup` 均 rc=1、stdout 零字节、stderr 为 `没有可备份的学习表: <根>\n`，且当前根没有新建 `learning/backups` 以外的文件、没有导入任何权重。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b223.md` 之外的文件；不改不带 `--from-backup` 或 `--backup` 时的行为与输出；不改 `bundle`/`diff`/`restore`/`verify`/`backup` 等其他子命令行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`runPullCommand`/`runUnbundleCommand` 参数分派、`runPullFromBackup`/`runUnbundleFromBackup` 备份逻辑、4 条新 `--selftest` 断言（总数 108 → 112）。
- `VERSION` 第三位 +1（`0.3.88` → `0.3.89`，开工现读）。
- `docs/verification/b223.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b223.md`）；
  - `cat VERSION` → `0.3.89`；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=112 pass=112 fail=0`；
  - `./build/huixin-sync --help` 里 `pull`、`unbundle` 各两行（含新 `--backup` 快照语义）；
  - 真 CLI 演示（`mktemp -d` 造数据根与两份快照）：`pull --from-backup latest --backup` 与 `unbundle --from-backup <码> --backup --json` 的 rc/stdout 原文、打印新码、`cmp` 备份目录与导入前当前表、源快照目录 `sha256sum` 前后一致；无当前学习表时两类命令 rc=1、stdout 0 字节、stderr 原文；不带 `--backup` 的输出与 b222 口径一致；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.89_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.89_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=112 pass=112 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.89)`；
  - `./build/huixin-sync --version` → `huixin-sync 0.3.89`；`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1046 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b223.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
