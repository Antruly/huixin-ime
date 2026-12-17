# 任务：b233——unbundle --backup 配 --keep <N>（task-b233，Closes #1076）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync unbundle --backup` 每次导入前都会给当前学习表打一份快照，反复导入会让 `learning/backups/` 无限堆积。b230 已给 `backup`、b231 给 `restore --backup`、b232 给 `pull --backup` 加了 `--keep <N>`，本单给 `unbundle` 补同一个开关（文件模式与 `--from-backup` 模式都支持）：权重、用户词库、敲错表三份都导入成功且已打出新快照后，按现有 `prune` 同规则只留最近 N 份。不带 `--keep` 时行为与输出逐字节不变。

## 已核实事实

- `origin/main` = `9173369`（b232 已合，`VERSION=0.3.98`，`./build/huixin-sync --selftest` 为 `total=148 pass=148 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（应为 `0.3.99`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 152）。
- `tools/sync.cpp`（`origin/main` 行号；动手前按函数名/文案 grep 复核）：
  - 第 61 行是 `usage()` 里的 `unbundle` 用法行：`"  unbundle <导出文件> --code <6位> | --from-backup <配对码>|latest [--json] [--data-dir <根>] [--backup] [--verify]\n"`；第 62 行是其说明。`diff` 两行在第 63–64 行，本单不动。
  - `runUnbundle` 定义在第 1477 行：`int runUnbundle(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool backup, bool json, std::ostream &out, std::ostream &err)`。流程：验码 → `backupLearningTables(root, code, err)` → `importWeights` → `appendUniqueLines(userdict)` → `appendUniqueLines(typos)` → 输出块（JSON 键序 `weights_added,weights_merged,weights_bad,userdict_added,typos_added[,backup]`；文本 `weights_added=… weights_merged=… weights_bad=… userdict_added=… typos_added=…\n` 后可选一行 `backup=learning/backups/<code>\n`）。**把 `int keep = 0` 追加在 `err` 之后作默认参数**，既有调用点不用逐处改（`runUnbundle(` 在 selftest 里另有 12 处调用）。
  - `runUnbundleFromBackup` 定义在第 1550 行：`int runUnbundleFromBackup(const std::string &backupCode, const std::string &dataDir, bool hasDataDir, bool backup, bool verify, bool json, std::ostream &out, std::ostream &err)`；`backupCurrentTables(root, backup, code, newBackupCode, err)` 在其内，导入权重与追加用户词库/敲错表之后是输出块（文本 `backup=learning/backups/<newBackupCode>\n`，JSON 追加 `"backup"` 键）。同样在 `err` 后加 `int keep = 0`；第 1744 行由 `runUnbundleCommand` 调用时把 keep 透传进去。
  - `runUnbundleCommand` 定义在第 1673 行，参数循环在第 1684–1737 行左右（现有 `--code`/`--from-backup`/`--data-dir`/`--backup`/`--verify`/`--json`）；第 1744 行调 `runUnbundleFromBackup`、第 1755 行调 `runUnbundle`。
  - **现成参考实现是 b232 的 `pull --keep`**（在本文件里）：`runPullCommand` 第 921–1000 行的 `isKeep`/`keepRaw` 解析块（`--keep <N>` 与 `--keep=<N>`、空串/非纯数字/0/超 `2147483647` 退 2、合法重复最后一次生效、循环结束后 `if (keep > 0 && !backup)` 退 2），`runPull` 第 515–533 行、`runPullFromBackup` 第 869–887 行的裁剪与输出追加块（`backup=… kept=<kept> pruned=<pruned.size()>`；JSON `,"keep":<N>,"kept":<kept>,"pruned":<pruned.size()>`）。照抄到 `runUnbundle`/`runUnbundleFromBackup`/`runUnbundleCommand` 即可，注意 `unbundle` 有两段追加写（userdict、typos），裁剪与输出必须放在**全部三份写成功之后**，任一写失败保持原退出码 1 且不裁剪。
  - `pruneBackups` 前向声明在第 474 行（第 2348 行还有一处重复声明）、定义在第 2458 行：`int pruneBackups(const std::filesystem::path &backupsDir, int keep, bool dryRun, std::size_t &kept, std::vector<std::string> &removed, std::ostream &err)`；按快照目录修改时间降序、同时间码升序保留前 `keep` 份，只扫 6 位数字目录。`runBackup`（第 2351 行）、`runRestore`（第 2534 行）、`runPull`（第 520 行）、`runPullFromBackup`（第 874 行）已是现成用法。
  - `selftest()` 从第 3142 行开始，末尾 `std::filesystem::remove_all(work, ec);` 在第 10595 行，新断言追加在它之前（第 148 条断言结束后）；可复用 b232 的 `binary`/`writeAll`/`digestOf`/`last_write_time`/`splitLines` 夹具写法（第 10230–10594 行）。
- `scripts/check-cli-selftest.sh` 现为 `total=36 pass=36 fail=0`（sync 行为 `pass=148 fail=0`）；`scripts/check-deb.sh` 现为 `total=39 pass=39 fail=0`。

## 要做

1. `usage()` 第 61–62 行：`unbundle` 用法行改为 `unbundle <导出文件> --code <6位> | --from-backup <配对码>|latest [--json] [--data-dir <根>] [--backup] [--keep <N>] [--verify]`，说明补「--keep 仅与 --backup 同用：打完备份后只留最近 N 份（含新备份）」。`unbundle` 以外其它子命令的用法与说明不动。
2. `runUnbundle` 与 `runUnbundleFromBackup` 各在 `err` 之后加 `int keep = 0`；函数内不改既有输出路径的语义。三份表都写成功之后，若 `backup && keep > 0`（快照模式再加 `!newBackupCode.empty()`），对 `root/learning/backups` 调 `pruneBackups(..., keep, false, kept, pruned, err)`；返回非 `kExitOk` 时退 1（沿用其已有报错文案）。删除只动 6 位数字快照目录，源快照也参与排序、可能被删。
3. 输出：仅在 `backup && keep > 0` 时追加——文本把 ` kept=<kept> pruned=<pruned.size()>` 接在 `backup=learning/backups/<码>` 那一行行末（同一行、单行输出，不改前面的 `weights_added=…` 行）；JSON 在右花括号前追加 `,"keep":<N>,"kept":<kept>,"pruned":<pruned.size()>`（放在可选 `"backup"` 键之后；既有键名与顺序都不动）。不带 `--keep` 时文本与 JSON 逐字节不变。
4. `runUnbundleCommand` 解析 `--keep <N>` 与 `--keep=<N>`，规则与 `restore --keep` / `pull --keep` 完全一致（纯十进制、≥1、≤2147483647；缺值/空串/非法/重复任一次非法退 2、stdout 零字节；合法重复以最后一次为准）；`--keep` 不带 `--backup` 退 2；`--keep` 在文件模式与 `--from-backup` 模式都生效，可与 `--verify`、`--json` 自由组合；所有用法错误 stdout 零字节、不写盘。
5. `--selftest` 在现读基数上 +4 条（现为 148 → 152），夹具放 `work` 下独立子目录，断言必须真增 4 条 PASS：
   ① 文件模式文本：造 3 份旧快照（用 `last_write_time` 设递增旧时间）+ 与快照不同的当前三表 + 一份 bundle 导出文件（用现有 `runBundle`/`writeAll` 生成并算 `digestOf` 取码），调 `runUnbundle(file, code, root, true, true, false, out, err, 2)`：退 0、stderr 空、第一行 `weights_added=<a> weights_merged=<m> weights_bad=<b> userdict_added=<u> typos_added=<t>\n`（与同夹具 `keep=0` 结果相同）、第二行恰为 `backup=learning/backups/<code> kept=2 pruned=2\n`，`learning/backups/` 恰剩新快照 `<code>` 与原本最新一份共 2 份、最旧两份目录已删、非 6 位目录未删，当前 weights/userdict/typos 已含导出内容；
   ② 文件模式 JSON：同型新根 `runUnbundle(..., backup=true, json=true, keep=2)` 单行 JSON 含 `"backup":"learning/backups/<code>","keep":2,"kept":2,"pruned":2` 且原有 `weights_added`/`weights_merged`/`weights_bad`/`userdict_added`/`typos_added` 键与顺序不变；另对同根调 `keep=0`（`backup=true`）输出与改前格式逐字节相同且不含 `keep`/`kept`/`pruned` 字样；
   ③ 参数面（`main` 分派真 CLI 或等价断言）：`unbundle <文件> --code <码> --keep 2`（无 `--backup`）、`unbundle <文件> --code <码> --backup --keep 0`、`--keep=-1`、`--keep abc`、`--keep` 缺值、`unbundle --from-backup latest --keep 2`，均退 2、stdout 零字节、`learning/backups/` 前后目录集合相等、三份学习表前后字节相同；
   ④ 快照模式：造源快照与 3 份旧快照，调 `runUnbundleFromBackup(code, root, true, true, false, false, out, err, 1)`：退 0、文本第二行恰为 `backup=learning/backups/<新码> kept=1 pruned=<m>\n`、`learning/backups/` 恰剩 1 份且为 `<新码>`、三份表已合并/追加；另 `runUnbundleFromBackup(..., json=true, keep=2)` 单行 JSON 同时含 `"backup":"learning/backups/<新码>"` 与 `"keep":2,"kept":2,"pruned":<m>`；既有 148 条断言保持 PASS。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b233.md` 之外的文件；不改 `pull`/`unbundle` 不带 `--keep` 时的输出与退出码；不改 `bundle`/`pack`/`diff`/`restore`/`backup`/`prune`/`verify`/`status` 行为与输出；不改 `pruneBackups` 排序规则。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`runUnbundle`/`runUnbundleFromBackup` 签名与裁剪调用、输出追加键、`runUnbundleCommand` 的 `--keep` 解析、4 条新 `--selftest` 断言（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.98` → `0.3.99`）。
- `docs/verification/b233.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b233.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version`（两处一致）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `unbundle` 两行（含 `--keep` 说明）；
  - 真 CLI 演示（`mktemp -d` 造数据根、三份表，先造 3 份旧快照并 `touch -d` 设递增旧时间，再 `bundle` 出导出文件）：`unbundle <导出文件> --code <码> --backup --keep 2 --data-dir <根>` 文本输出原文（含 `backup=learning/backups/<码> kept=2 pruned=2`）与 `ls learning/backups` 剩 2 份；同型新根 `unbundle --from-backup latest --backup --keep 2 --json` 单行 JSON 含 `keep`/`kept`/`pruned` 与原有键；不带 `--keep` 的 `unbundle --backup` 输出与原格式一致；`unbundle <导出文件> --code <码> --keep 2`（无 `--backup`）、`--keep 0`、`--keep=-1`、`--keep abc`、`--keep` 缺值、`unbundle --from-backup latest --keep 2` 分别贴退出码与 stdout 零字节（`wc -c`）及快照树不变；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)`、`PASS huixin-sync --version (huixin-sync <新版本>)`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1076 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b233.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
