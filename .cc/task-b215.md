# 任务：b215——huixin-sync restore --verify：还原前校验快照配对码（task-b215，Closes #1022）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`restore` 只认快照目录名，不看内容：快照被手工改过、拷坏、或从别的机器搬来时照样覆盖当前学习表。b213/b214 已经有重算配对码的口径（`verify` / `verify --all`），本单给 `restore` 加 `--verify`：还原前先按同一口径重算配对码并与目录名比对，不匹配退 3 且不写盘。不带 `--verify` 时行为完全不变，兼容现有脚本与自检。

## 已核实事实

- `origin/main` = `b21e727`（b214 已合），`VERSION` = `0.3.80`（本轮开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.81`），`tools/sync.cpp` 共 4982 行。
- `tools/sync.cpp`（`origin/main`）：
  - 退出码常量第 36–40 行：`kExitOk = 0`、`kExitFail = 1`、`kExitUsage = 2`、`kExitMismatch = 3`。
  - `usage()` 第 68–69 行是 `restore` 两行：
    `  restore [<配对码> | --latest] [--json] [--dry-run] [--data-dir <根>]`
    `                             把该快照里的学习表原样复制回数据根；--latest 不带码时取修改时间最新一份；--dry-run 只预览不写盘；--json 输出单行 JSON`
    第 77 行是退出码说明 `退出码: 0 成功，1 读写失败，2 用法错误或头行不对，3 配对码不匹配`。
  - `runRestore` 第 1332–1400 行：签名 `int runRestore(const std::string &code, const std::string &dataDir, bool hasDataDir, bool dryRun, bool json, std::ostream &out, std::ostream &err)`。开头 `isSixDigits(code)` → `resolveRoot` → 查 `learning/backups/<码>` 是否存在（不存在报 `备份不存在: learning/backups/<码>` 退 1）→ 依次复制 `weights.tsv`、`userdict.txt`、`typos.tsv`（只拷快照里存在的份，`dryRun` 时不写盘、不建目录）→ 文本 `restored=learning/backups/<码> files=<n>`、JSON `{"code":"…","files":n,"dry_run":true|false}` → 退 `kExitOk`。
  - `runRestoreLatest` 第 1396–1412 行：`collectSnapshots(backupsDir)` 取最新一份（空则 `没有可还原的快照: learning/backups` 退 1），再调 `runRestore(snapshots.front().code, dataDir, hasDataDir, dryRun, json, out, err)`。
  - `runVerify` 第 1415–1484 行：重算口径固定按 `weights.tsv`、`userdict.txt`、`typos.tsv` 顺序读原始字节拼 `material`，`digestOf(material).code` 与目录名比对；`files == 0` 时该份 `code = "-"` 且不匹配。
  - `main()` 的 `restore` 分派在 4837–4885 行（参数循环认 `--dry-run`、`--json`、`--latest`、`--data-dir`、`--data-dir=`、位置码；互斥判断 `(latest && haveCode) || (!latest && !haveCode) || (!latest && !isSixDigits(code))` → `usage` 退 `kExitUsage`；末尾 4880、4883 行分别调 `runRestoreLatest` / `runRestore`）。
  - `runRestore` 全部调用点：1409（`runRestoreLatest` 内）、2620、2643、2684、3042、3059、3238、3267、3273（自检）、4883（分派）。`runRestoreLatest` 全部调用点：3678、3699、3723、3760（自检）、4880（分派）。
- `--selftest` 现有 **76** 条断言（`grep -c 'harness.check(' tools/sync.cpp` = 76），末行 `total=76 pass=76 fail=0`；最后一条断言（76）结束于 4490 行，4492 行是 `std::filesystem::remove_all(work, ec);`，4493–4494 行打印 `total=…`。新断言追加在 4490 行之后、4492 行之前，总数为 76 → 80。
- `docs/verification/b214.md` 记录：`./build/huixin-sync --selftest` 末行 `total=76 pass=76 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.80` → `0.3.81`）。

## 要做

1. `usage()` 第 68 行 `restore` 用法行改成：
   `  restore [<配对码> | --latest] [--json] [--dry-run] [--verify] [--data-dir <根>]`
   第 69 行说明行在 `--json 输出单行 JSON` 之前补 `--verify 还原前按快照内三份表重算配对码，不匹配退 3 不写盘；`，其余行与退出码说明保持不动。
2. `runRestore` 加 `bool verify` 参数（放在 `dryRun` 之后、`json` 之前或 `json` 之后均可，但签名与所有调用点一次改齐，不要留默认参数造成调用点漏改）：
   - 找到快照目录后、**任何写盘/建目录之前**（`--dry-run` 也要校验），若 `verify`：
     - 固定按 `weights.tsv`、`userdict.txt`、`typos.tsv` 顺序重读快照内存在的表，拼 `material`，`files` 计存在份数；
     - `files == 0` 记 `recomputed = "-"` 且判不匹配；否则 `recomputed = digestOf(material).code`，`match = (recomputed == code)`；
     - 不匹配：`err << "配对码不匹配: learning/backups/" << code << " 重算=" << recomputed << '\n'`，退 `kExitMismatch`，stdout 零字节，不写盘、不建目录。
   - 通过后复制与输出逻辑与原来完全一致（文本行、JSON 键都不变；JSON 不加字段）。
3. `runRestoreLatest` 加 `bool verify` 参数，透传给 `runRestore`（无快照仍按原逻辑退 1）。
4. `main()` 的 `restore` 分派：
   - 参数循环认 `--verify` 布尔开关；
   - `--verify` 可与 `--dry-run`、`--json`、`--latest` 任意组合；其余参数错误分支（未知参数、多余位置码、`--latest` 与码同给、非 6 位码、`--data-dir` 缺值）行为不变，仍退 2 且 stdout 零字节；
   - 4880、4883 行调用带上 `verify`。
5. 更新自检里全部既有 `runRestore(` / `runRestoreLatest(` 调用点：补 `false` 对应 `verify` 参数，既有断言名称与期望输出保持不变（76 条仍须全绿）。
6. `--selftest` 新增四条断言（夹具用 `work` 下独立子目录；正常快照用 `digestOf(material).code` 算码后写入 `learning/backups/<码>`，篡改用改 `weights.tsv` 首字节），总数 76 → 80：
   ① `restore --verify` 正常快照：rc=0、stderr 空、输出 `restored=learning/backups/<码> files=3`，三份表还原成功，前后 `snapshotRoot` 对比只多/只变了目标三份表（至少目标三份内容等于快照）；
   ② `restore --verify` 篡改快照：rc=3、stdout 零字节、stderr 含 `配对码不匹配: learning/backups/<码> 重算=`，`snapshotRoot` 前后完全相同（不覆盖现有学习表、不建目录）；同一快照不带 `--verify` 再跑 rc=0 且照常还原；
   ③ `restore --verify` 空快照目录（只有目录没表）：rc=3、stdout 零字节、stderr 含 `重算=-`，`snapshotRoot` 前后相同；
   ④ 组合：`--verify --dry-run` 对篡改快照 rc=3 且 stdout 零字节、不写盘；对正常快照 `--verify --dry-run` rc=0、`dry_run` 输出且不写盘；`--verify --latest` 对含正常+篡改快照的根按最新一份（把最新设为篡改的那份或正常的那份均可，断言按设置）校验并给出预期退出码。
7. 新建 `docs/verification/b215.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。`## 3. 原始输出` 贴本分支真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b215.md`）；
   - `cat VERSION` → `0.3.81`；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=80 pass=80 fail=0`；
   - `./build/huixin-sync --help` 里 `restore` 两行（含 `--verify` 与「不匹配退 3 不写盘」语义）；
   - 真 CLI 演示（`mktemp -d` 造数据根，写三份学习表）：`backup` 得正常快照后 `restore <码> --verify`（rc=0、`files=3`）；改快照 `weights.tsv` 一字节后 `restore <码> --verify`（rc=3、stdout 0 字节、stderr 原文 `配对码不匹配: learning/backups/<码> 重算=<码>`、学习表现有内容 `sha256sum` 前后不变）；不带 `--verify` 的 `restore <码>` 仍 rc=0；`restore <码> --verify --dry-run` 对篡改快照 rc=3 不写盘；空快照目录 `123456` 跑 `restore 123456 --verify`（rc=3、stdout 0 字节、stderr 含 `重算=-`）；参数错（`restore --latest 123456 --verify`、未知参数）rc=2、stdout 0 字节；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.81_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.81_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=80 pass=80 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.81)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.81`；`git diff --check` 无输出。
8. `## 4. 结论` 逐条核对上面 1–7 与 #1022 验收条目，写清每条对应 §3 哪段输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b215.md` 之外的文件；不改 `restore` 不带 `--verify` 时的行为与输出；不改 `verify` / `verify --all` 行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`runRestore`、`runRestoreLatest`、`main()` 分派、既有调用点更新与 4 条新 `--selftest` 断言。
- `VERSION` 第三位 +1（`0.3.80` → `0.3.81`，开工现读）。
- `docs/verification/b215.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `restore --verify` 匹配/篡改/空快照/参数错的原始输出（含退出码与 stdout 字节数）；
  - `huixin-sync --selftest` 末行 `total=80 pass=80 fail=0`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b215.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
