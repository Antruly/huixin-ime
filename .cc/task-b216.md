# 任务：b216——huixin-sync restore --backup：还原前先给当前学习表打快照，输出附快照码（task-b216，Closes #1025）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`restore` 直接用快照覆盖当前学习表，覆盖前不保留现场，误还原没有退路。`pull` / `unbundle` 已有 `--backup`，`restore` 缺同样的保护。本单给 `restore` 加 `--backup`：`--verify` 校验通过之后、覆盖之前，按 `backup` 同一口径给当前学习表打快照并在输出附码。不带 `--backup` 时行为与输出完全不变。

## 已核实事实

- `origin/main` = `adb4e7e`（b215 已合），`VERSION` = `0.3.81`（开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.82`），`tools/sync.cpp` 共 5278 行。
- `tools/sync.cpp`（`origin/main`）：
  - 退出码常量：`kExitOk = 0`、`kExitFail = 1`、`kExitUsage = 2`、`kExitMismatch = 3`。
  - `usage()` 第 68–69 行是 `restore` 两行：
    `  restore [<配对码> | --latest] [--json] [--dry-run] [--verify] [--data-dir <根>]`
    `                             把该快照里的学习表原样复制回数据根；--latest 不带码时取修改时间最新一份；--dry-run 只预览不写盘；--verify 还原前按快照内三份表重算配对码，不匹配退 3 不写盘；--json 输出单行 JSON`
  - `runBackup` 第 1195 行：签名 `int runBackup(const std::string &dataDir, bool hasDataDir, bool json, bool dryRun, std::ostream &out, std::ostream &err)`；按 `learning/weights.tsv`、`userdict.txt`、`learning/typos.tsv` 顺序读原始字节拼 `material`，`files == 0` 报 `没有可备份的学习表: <root>` 退 1；`code = digestOf(material).code`；`!dryRun` 时调 `backupLearningTables(root, code, err)` 落 `learning/backups/<code>/`。
  - `runRestore` 第 1332 行：签名 `int runRestore(const std::string &code, const std::string &dataDir, bool hasDataDir, bool dryRun, bool verify, bool json, std::ostream &out, std::ostream &err)`。流程：查快照目录 → 若 `verify` 按 `weights.tsv`、`userdict.txt`、`typos.tsv` 重算并比对（不匹配 `err << "配对码不匹配: learning/backups/" << code << " 重算=" << recomputed << '\n'` 退 `kExitMismatch`，stdout 零字节）→ 复制存在的三份表（`dryRun` 不写）→ 输出：文本 `restored=learning/backups/<码> files=<n>`，JSON `{"code":"…","files":n,"dry_run":true|false}`。
  - `runRestoreLatest` 第 1424 行：签名 `int runRestoreLatest(const std::string &dataDir, bool hasDataDir, bool dryRun, bool verify, bool json, std::ostream &out, std::ostream &err)`，取最新快照后调 `runRestore`（第 1438 行）。
  - `main()` 的 `restore` 分派在 5130 行起：参数循环认 `--dry-run`、`--verify`、`--json`、`--latest`、`--data-dir`、`--data-dir=`、位置码；5176、5179 行分别调 `runRestoreLatest` / `runRestore`。
  - `runRestore` 全部调用点：1438、2649、2672、2713、3071、3088、3267、3296、3302（自检）、4548、4610、4620、4655、4691、4749（自检）、5179（分派）。`runRestoreLatest` 全部调用点：3707、3729、3754、3792（自检）、4760（自检）、5176（分派）。
  - 自检现有 **80** 条断言（`grep -c 'harness.check(' tools/sync.cpp` = 80），末行 `total=80 pass=80 fail=0`；最后一条断言（80）的收尾块在 4782–4783 行，4785 行是 `std::filesystem::remove_all(work, ec);`，4786–4787 行打印 `total=…`。新断言追加在 4783 行之后、4785 行之前，总数为 80 → 84。
- `docs/verification/b215.md` 记录：`./build/huixin-sync --selftest` 末行 `total=80 pass=80 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`build/huixin-ime_0.3.81_amd64.deb`。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.81` → `0.3.82`）。

## 要做

1. `usage()` 第 68 行 `restore` 用法行改成：
   `  restore [<配对码> | --latest] [--json] [--dry-run] [--verify] [--backup] [--data-dir <根>]`
   第 69 行说明行在 `--json 输出单行 JSON` 之前补 `--backup 覆盖前先给当前学习表打快照；`，其余行与退出码说明保持不动。
2. `runRestore` 增加 `bool backup` 参数（紧挨 `verify` 之后，签名与全部调用点一次改齐，不留默认参数）：
   - 顺序固定：找到快照 → `verify` 校验（失败退 3、stdout 零字节、不写盘、**不打快照**）→ 若 `backup` 给当前学习表打快照 → 复制 → 输出。
   - 打快照口径与 `runBackup` 完全一致：按 `learning/weights.tsv`、`userdict.txt`、`learning/typos.tsv` 顺序读当前数据根里存在的表原始字节拼 `material`，`files` 计存在份数；
     - `files == 0`：跳过快照，`backupCode = "-"`；
     - `files > 0`：`backupCode = digestOf(material).code`；`!dryRun` 时调 `backupLearningTables(root, backupCode, err)`，失败退 `kExitFail`（stdout 零字节）；`dryRun` 时只算码不写盘、不建目录。
   - 复制与不带 `--backup` 时逻辑不变；`dryRun` 仍不复制、不写盘。
   - 输出：不带 `backup` 时文本/JSON 与现在逐字节相同；带 `backup` 时文本 `restored=learning/backups/<码> files=<n> backup=<backupCode>`，JSON 在 `"dry_run":…` 后加 `,"backup":"<backupCode>"`（键顺序：`code`、`files`、`dry_run`、`backup`）。
3. `runRestoreLatest` 增加 `bool backup` 参数并透传给 `runRestore`（位置与 `verify` 相同，紧挨 `verify` 之后）。
4. `main()` 的 `restore` 分派：参数循环认 `--backup` 布尔开关；`--backup` 可与 `--latest`、`--dry-run`、`--verify`、`--json` 任意组合；其余参数错误分支行为不变（退 2、stdout 零字节）；5176、5179 行调用带上 `backup`。
5. 更新自检里全部既有 `runRestore(` / `runRestoreLatest(` 调用点：补 `false` 对应 `backup` 参数，既有断言名称与期望输出保持不变（80 条仍须全绿）。
6. `--selftest` 新增四条断言（夹具用 `work` 下独立子目录），总数 80 → 84：
   ① `restore --backup` 正常快照：数据根当前已有三份学习表（与快照内容不同），rc=0、stderr 空、输出 `restored=learning/backups/<码> files=3 backup=<新码>`，新码目录存在且其内三份表字节等于还原前的当前表；`learning/backups/` 下多出 `<新码>` 而原快照未变；
   ② `restore --backup --dry-run`：rc=0、输出含 `dry_run` 与 `backup=<新码>`，但数据根学习表字节不变、`learning/backups/<新码>` 目录未创建；
   ③ 空数据根（无任何学习表）`restore --backup`：rc=0、输出 `backup=-`（JSON 也含 `"backup":"-"`），还原照常把快照表写回；再测 `--backup --json` 输出键含 `"code"`、`"files"`、`"dry_run"`、`"backup"`；
   ④ `restore --backup --verify` 对篡改快照：rc=3、stdout 零字节、stderr 含 `配对码不匹配: learning/backups/<码> 重算=`，且当前学习表字节与 `learning/backups/` 快照列表前后完全相同（既没覆盖也没打新快照）；不带 `--backup` 的 `restore` 文本/JSON 与原来逐字节相同。
7. 新建 `docs/verification/b216.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。`## 3. 原始输出` 贴本分支真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b216.md`）；
   - `cat VERSION` → `0.3.82`；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=84 pass=84 fail=0`；
   - `./build/huixin-sync --help` 里 `restore` 两行（含 `--backup` 与「覆盖前先给当前学习表打快照」语义）；
   - 真 CLI 演示（`mktemp -d` 造数据根，写三份学习表，`backup` 得快照 `<码>`，再把当前表改成另一版内容）：`restore <码> --backup`（rc=0、stdout 含 `restored=learning/backups/<码> files=3 backup=<新码>`、`learning/backups/<新码>` 内三份表 sha256 等于还原前的当前表、当前表 sha256 变成快照内容）；同一快照再 `restore <码> --backup --dry-run --json`（rc=0、stdout 单行 JSON 含 `"backup":"…"`、`"dry_run":true`，备份目录数与当前表 sha256 不变）；空根 `restore <码> --backup`（rc=0、stdout 含 `backup=-`）；篡改快照 `restore <码> --backup --verify`（rc=3、stdout 0 字节、stderr 原文、备份目录列表与当前表 sha256 前后不变）；不带 `--backup` 的 `restore <码>` 输出仍为 `restored=learning/backups/<码> files=3`、`--json` 仍只有 `code/files/dry_run` 三个键；参数错（未知参数、多余位置码）rc=2、stdout 0 字节；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.82_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.82_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=84 pass=84 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.82)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.82`；`git diff --check` 无输出。
8. `## 4. 结论` 逐条核对上面 1–7 与 #1025 验收条目，写清每条对应 §3 哪段输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b216.md` 之外的文件；不改不带 `--backup` 时的 `restore` 行为与输出；不改 `backup` / `verify` / `prune` 等其他子命令行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`runRestore`、`runRestoreLatest`、`main()` 分派、既有调用点更新与 4 条新 `--selftest` 断言。
- `VERSION` 第三位 +1（`0.3.81` → `0.3.82`，开工现读）。
- `docs/verification/b216.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `restore --backup` 正常/`--dry-run`/空根/`--verify` 篡改/不带 `--backup` 的原始输出（含退出码与 stdout 字节数）；
  - `huixin-sync --selftest` 末行 `total=84 pass=84 fail=0`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b216.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
