# 任务：b217——huixin-sync restore --exact：还原三份表集合，快照里没有的表从数据根移除（task-b217，Closes #1028）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`restore` 只复制快照里存在的表，数据根多出来的表原样留着，还原后三份表集合与快照时点不一致。本单给 `restore` 加 `--exact`：复制完快照里存在的表后，把数据根里快照没有的那几份学习表删掉，输出附 `removed=<n>`。不带 `--exact` 时行为与输出完全不变（既有断言「restore 只还原快照里的文件」锁着）。

## 已核实事实

- `origin/main` = `20f39d6`（b216 已合），`VERSION` = `0.3.82`（开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.83`），`tools/sync.cpp` 共 5597 行。
- `tools/sync.cpp`（`origin/main`）：
  - 退出码常量：`kExitOk = 0`、`kExitFail = 1`、`kExitUsage = 2`、`kExitMismatch = 3`。
  - `usage()` 第 68–69 行是 `restore` 两行：
    `  restore [<配对码> | --latest] [--json] [--dry-run] [--verify] [--backup] [--data-dir <根>]`
    `                             把该快照里的学习表原样复制回数据根；--latest 不带码时取修改时间最新一份；--dry-run 只预览不写盘；--verify 还原前按快照内三份表重算配对码，不匹配退 3 不写盘；--backup 覆盖前先给当前学习表打快照；--json 输出单行 JSON`
  - `runRestore` 第 1332 行：签名 `int runRestore(const std::string &code, const std::string &dataDir, bool hasDataDir, bool dryRun, bool verify, bool backup, bool json, std::ostream &out, std::ostream &err)`。流程：查快照目录（不存在报 `备份不存在: learning/backups/<码>` 退 1）→ `verify` 校验（不匹配报 `配对码不匹配: learning/backups/<码> 重算=<码>` 退 `kExitMismatch`，stdout 零字节）→ `backup` 给当前表打快照（`files == 0` 时 `backupCode = "-"`）→ 按 `weights.tsv`→`learning/weights.tsv`、`userdict.txt`→`userdict.txt`、`typos.tsv`→`learning/typos.tsv` 顺序复制快照里存在的表（`dryRun` 不写）并计 `copied` → 输出：文本 `restored=learning/backups/<码> files=<n>`（带 `backup` 时再附 ` backup=<码>`），JSON `{"code":"…","files":n,"dry_run":true|false}`（带 `backup` 时加 `,"backup":"…"`）。
  - `runRestoreLatest` 第 1460 行：签名 `int runRestoreLatest(const std::string &dataDir, bool hasDataDir, bool dryRun, bool verify, bool backup, bool json, std::ostream &out, std::ostream &err)`，第 1474 行调 `runRestore`。
  - `main()` 的 `restore` 分派在 5446 行起：参数循环认 `--dry-run`、`--verify`、`--backup`、`--json`、`--latest`、`--data-dir`、`--data-dir=`、位置码；5495 行调 `runRestoreLatest`、5498 行调 `runRestore`。
  - `runRestore` 全部调用点：2685、2708、2749、3107、3124、3303、3332、3338、4584、4646、4656、4691、4727、4785、4854、4914、4918、4969、4977、5046、5069、5073、5498（自检 22 处 + 分派 1 处）。`runRestoreLatest` 全部调用点：1474（内部转调）、3828、4796、5495。
  - 自检现有 **84** 条断言（`grep -c 'harness.check(' tools/sync.cpp` = 84），末行 `total=84 pass=84 fail=0`；最后一条断言（84）的收尾块在 5099 行，5101 行是 `std::filesystem::remove_all(work, ec);`，5102–5103 行打印 `total=…`。新断言追加在 5099 行之后、5101 行之前，总数为 84 → 88。
- `docs/verification/b216.md` 记录：`./build/huixin-sync --selftest` 末行 `total=84 pass=84 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`build/huixin-ime_0.3.82_amd64.deb`。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.82` → `0.3.83`）。

## 要做

1. `usage()` 第 68 行 `restore` 用法行改成：
   `  restore [<配对码> | --latest] [--json] [--dry-run] [--verify] [--backup] [--exact] [--data-dir <根>]`
   第 69 行说明行在 `--json 输出单行 JSON` 之前补 `--exact 把快照里没有的学习表从数据根删掉；`，其余行与退出码说明保持不动。
2. `runRestore` 增加 `bool exact` 参数（紧挨 `backup` 之后、`json` 之前，签名与全部调用点一次改齐，不留默认参数）：
   - 顺序固定：找到快照 → `verify` 校验（失败退 3、stdout 零字节、不写盘、**不打快照、不删表**）→ 若 `backup` 打快照（现有逻辑，在删表之前）→ 复制快照里存在的表 → 若 `exact` 删快照里没有的表 → 输出。
   - `exact` 的删表范围固定为三份：`learning/weights.tsv`、`userdict.txt`、`learning/typos.tsv`；对每份「数据根存在且快照目录 `learning/backups/<code>/` 里不存在对应文件」的表计数并删除；`dryRun` 时只计数不删。
   - 删除失败（`std::filesystem::remove` 返回错误）：`err << "删除多余学习表失败: " << path << '\n'`，退 `kExitFail`，stdout 零字节。
   - 输出：不带 `exact` 时文本/JSON 与现在逐字节相同；带 `exact` 时文本在 `files=<n>`（及可选 ` backup=<码>`）之后附 ` removed=<n>`，JSON 在可选 `"backup"` 之后加 `,"removed":<n>`（键顺序：`code`、`files`、`dry_run`、可选 `backup`、可选 `removed`）。
3. `runRestoreLatest` 增加 `bool exact` 参数（紧挨 `backup` 之后）并透传给 `runRestore`。
4. `main()` 的 `restore` 分派：参数循环认 `--exact` 布尔开关；`--exact` 可与 `--latest`、`--dry-run`、`--verify`、`--backup`、`--json` 任意组合；其余参数错误分支行为不变（退 2、stdout 零字节）；5495、5498 行调用带上 `exact`。
5. 更新自检里全部既有 `runRestore(` / `runRestoreLatest(` 调用点：在 `backup` 实参之后、`json` 实参之前补 `false` 对应 `exact` 参数，既有断言名称与期望输出保持不变（84 条仍须全绿）。
6. `--selftest` 新增四条断言（夹具用 `work` 下独立子目录），总数 84 → 88：
   ① `restore --exact` 正常：快照里只有 `weights.tsv`，数据根当前三份表都在且内容不同；rc=0、stderr 空、输出 `restored=learning/backups/<码> files=1 removed=2`，`learning/weights.tsv` 变成快照字节，`userdict.txt` 与 `learning/typos.tsv` 不再存在，快照目录本身未变；
   ② `restore --exact --dry-run`：rc=0、输出含 `removed=2` 与 `dry_run`，数据根三份表内容与存在性不变、快照目录未变；
   ③ `restore --exact` 当前根与快照同为三份表：rc=0、输出 `restored=learning/backups/<码> files=3 removed=0`，`--exact --json` 输出键含 `"removed":0` 且不含 `"backup"`（同时验证 `--exact --backup --json` 键顺序为 `code`、`files`、`dry_run`、`backup`、`removed`）；
   ④ `restore --exact --verify` 对篡改快照：rc=3、stdout 零字节、stderr 含 `配对码不匹配: learning/backups/<码> 重算=`，数据根三份表字节与 `learning/backups/` 快照列表前后完全相同（既没删多余表也没打新快照）；不带 `--exact` 的 `restore` 仍保留多余表（既有断言 25 已覆盖，确认仍绿）。
7. 新建 `docs/verification/b217.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。`## 3. 原始输出` 贴本分支真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b217.md`）；
   - `cat VERSION` → `0.3.83`；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=88 pass=88 fail=0`；
   - `./build/huixin-sync --help` 里 `restore` 两行（含 `--exact` 与「把快照里没有的学习表从数据根删掉」语义）；
   - 真 CLI 演示（`mktemp -d` 造数据根，写三份学习表，`backup` 得快照 `<码>`，把当前表改成另一版内容）：先测不带 `--exact` 的 `restore <码>` 仍留多余表（`ls` 显示三份表、`files=2` 之类），再 `restore <码> --exact`（rc=0、stdout 含 `removed=`、多余表被删、剩余表 sha256 等于快照）；`--exact --dry-run --json`（rc=0、stdout 单行 JSON 含 `"removed":` 与 `"dry_run":true`，数据根文件列表与 sha256 不变）；`--exact --backup --json`（键顺序 `code`/`files`/`dry_run`/`backup`/`removed`，`learning/backups/<新码>` 内保存的是删除前的三份表）；`--exact --verify` 篡改快照（rc=3、stdout 0 字节、stderr 原文、数据根 sha256 与备份目录列表前后不变）；参数错（未知参数、多余位置码）rc=2、stdout 0 字节；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.83_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.83_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=88 pass=88 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.83)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.83`；`git diff --check` 无输出。
8. `## 4. 结论` 逐条核对上面 1–7 与 #1028 验收条目，写清每条对应 §3 哪段输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b217.md` 之外的文件；不改不带 `--exact` 时的 `restore` 行为与输出；不改 `backup` / `verify` / `prune` 等其他子命令行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`runRestore`、`runRestoreLatest`、`main()` 分派、既有调用点更新与 4 条新 `--selftest` 断言。
- `VERSION` 第三位 +1（`0.3.82` → `0.3.83`，开工现读）。
- `docs/verification/b217.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `restore --exact` 正常/`--dry-run`/`--backup`/`--verify` 篡改/不带 `--exact` 的原始输出（含退出码与 stdout 字节数）；
  - `huixin-sync --selftest` 末行 `total=88 pass=88 fail=0`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b217.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
