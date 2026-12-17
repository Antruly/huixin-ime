# 任务：b218——huixin-sync bundle --from-backup：把指定快照导出为数据包（task-b218，Closes #1031）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`bundle` 只从当前数据根导出三份学习表。要把某份旧快照搬到另一台机器，只能先 `restore` 覆盖当前表再 `bundle`，会把本机现场换掉。本单给 `bundle` 加 `--from-backup <6位配对码>`：从 `learning/backups/<码>/` 读快照里的三份学习表导出成数据包，不读也不改当前学习表。不带该开关时行为与输出逐字节不变。

## 已核实事实

- `origin/main` = `83b2505`（b217 已合），`VERSION` = `0.3.83`（开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.84`），`tools/sync.cpp` 共 5829 行。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 56–57 行是 `bundle` 两行：
    `  bundle <导出文件> [--json] [--data-dir <根>]`
    `                             从数据根导出权重、用户词库与敲错表；--json 输出单行 JSON`
  - `runBundle` 第 615 行：签名 `int runBundle(const std::string &file, const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`。流程：`resolveRoot` → `GlobalLearner`（`config.dir = root`）→ `weightsBody = learner.dump()`（只含数据行，无头行）→ `readOptionalFile` 读 `userdict.txt` 与 `learning/typos.tsv` → `filterSectionLines` 得两段（去空行与 `#` 开头行、每行补 `\n`）→ 按 `kBundleHeader`/`kWeightsSection`/`kUserdictSection`/`kTyposSection` 拼内容 → `writeFileAtomic` → `loadExport` 重新读盘取摘要 → 输出文本 `code=<码> sha256=<摘要> bytes=<n> entries=<总> weights=<w> userdict=<u> typos=<t>`，JSON `{"code":"…","sha256":"…","bytes":…,"entries":…,"weights":…,"userdict":…,"typos":…}`。
  - `filterSectionLines` 第 493 行、`countDataLines` 第 453 行、`writeFileAtomic` 第 519 行（原子写，失败清 `.tmp`）；`digestOf`/`runCode` 在 305 行、`runUnbundle` 在 792 行、`isSixDigits` 在其上方。
  - `bundle` 分派在 `main()` 第 5472–5511 行：参数循环认 `--data-dir`、`--data-dir=`、`--json`、位置文件；第 5507 行调 `runBundle`。
  - `runBundle` 全部调用点：2129、3555、3584（自检 3 处）、5507（分派 1 处）。
  - 自检现有 **88** 条断言（`grep -c 'harness.check(' tools/sync.cpp` = 88），末行 `total=88 pass=88 fail=0`；最后一条断言（88）收尾在 5323 行，5329 行是 `std::filesystem::remove_all(work, ec);`，5330–5331 行打印 `total=…`。新断言追加在 88 之后、5329 行之前，总数为 88 → 92。
  - 既有断言 8（2129 行附近）与 51（3555 行附近）锁着不带 `--from-backup` 的 `bundle` 文本与 JSON 输出，改完必须仍绿。
- 快照目录布局（`runBackup` 1195 行、`backupLearningTables` 360 行附近）：`learning/backups/<6位码>/` 下可选 `weights.tsv`（含 `# huixin-weights v1` 头行）、`userdict.txt`、`typos.tsv`，顺序固定。
- `docs/verification/b217.md` 记录：`./build/huixin-sync --selftest` 末行 `total=88 pass=88 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`build/huixin-ime_0.3.83_amd64.deb`。

## 要做

1. `usage()` 第 56 行 `bundle` 用法行改成：
   `  bundle <导出文件> [--from-backup <配对码>] [--json] [--data-dir <根>]`
   第 57 行说明行在 `--json 输出单行 JSON` 之前补 `--from-backup 从指定快照导出而不是当前学习表；`，其余子命令行与退出码说明保持不动。
2. `bundle` 分派（5472 行起）参数循环新增 `--from-backup`（取下一个参数为码，缺参数退 2）与 `--from-backup=<码>` 两种写法；`--from-backup` 与位置文件、`--json`、`--data-dir` 任意组合；码不是 6 位数字退 2、stdout 零字节。未知参数、多余位置参数、缺文件仍按现有分支退 2、stdout 零字节。
3. 新增从快照导出的实现（建议独立函数 `runBundleFromBackup`，不改 `runBundle` 既有签名与调用点；若选择给 `runBundle` 加参数，必须一次改齐 2129、3555、3584、5507 四处并保持既有断言全绿）：
   - `resolveRoot` 得数据根；快照目录固定 `learning/backups/<码>/`；驱动目录不存在报 `备份不存在: learning/backups/<码>`，退 `kExitFail`（1）、stdout 零字节、不创建输出文件。
   - 只读快照目录里的 `weights.tsv`、`userdict.txt`、`typos.tsv`：**不读当前数据根的这三份表，不建/不改快照与数据根任何文件**。
   - 三段段体口径与现有 `bundle` 一致：`filterSectionLines` 去空行与 `#` 开头行（`weights.tsv` 的 `# huixin-weights v1` 头行不进段体）、每行补一个 `\n`；段顺序 `weights`、`userdict`、`typos`；`entries = weights + userdict + typos`。
   - 快照目录存在但三份表都没有：报 `没有可导出的学习表: learning/backups/<码>`，退 1、stdout 零字节、不创建输出文件。
   - 内容拼法与 `runBundle` 相同（`kBundleHeader` + 三个段名），`writeFileAtomic` 写盘，写坏清理 `.tmp` 的语义沿用 `writeFileAtomic`。
4. 输出：不带 `--from-backup` 时与现在逐字节相同；带 `--from-backup` 时文本在 ` typos=<t>` 之后附 ` from_backup=<码>`，JSON 在 `"typos":<t>` 之后加 `,"from_backup":"<码>"`（键顺序：`code`、`sha256`、`bytes`、`entries`、`weights`、`userdict`、`typos`、`from_backup`）。
5. 导出的数据包：`huixin-sync code <文件>` 输出的配对码与 `bundle --from-backup` 输出一致；用同码 `unbundle --code <码> --data-dir <空根>` 能把快照内容还原（快照缺的表在空根里不出现；当前数据根独有的表绝不能出现在包里）。
6. `--selftest` 新增四条断言（夹具用 `work` 下独立子目录），总数 88 → 92：
   ① `bundle --from-backup <码>` 文本导出：快照 `learning/backups/<码>/` 三份表齐全，当前数据根三份表写成不同内容；rc=0、stderr 空、输出以 ` from_backup=<码>\n` 结尾且 `entries=… weights=… userdict=… typos=…` 计数与快照一致；包内三段只含快照内容（不含现行表内容）；导出前后当前数据根 `snapshotRoot(root)` 完全相同；
   ② `bundle --from-backup=<码> --json`：rc=0、stdout 单行、键序 `code`/`sha256`/`bytes`/`entries`/`weights`/`userdict`/`typos`/`from_backup`，`sha256`/`bytes` 与 `code <文件>` 的结果一致；
   ③ 错误分支：`--from-backup 999999`（目录不存在）rc=1、stdout 零字节、stderr 为 `备份不存在: learning/backups/999999\n`、目标文件不存在；`--from-backup 12345`、`--from-backup`（缺值）、`--from-backup abcdef` 均 rc=2、stdout 零字节；
   ④ 快照只有 `weights.tsv`（无 `userdict.txt`/`typos.tsv`），而当前数据根三份表齐全：导出 rc=0 且 `userdict=0 typos=0`、包内无 `userdict`/`typos` 数据行；把该包用输出里的码 `unbundle --code <码> --data-dir <空根>` 还原，空根里只有 `learning/weights.tsv`（含夹具权重行），`userdict.txt` 与 `learning/typos.tsv` 不存在（证明没有从当前数据根泄漏）。
7. 新建 `docs/verification/b218.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。`## 3. 原始输出` 贴本分支真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b218.md`）；
   - `cat VERSION` → `0.3.84`；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=92 pass=92 fail=0`；
   - `./build/huixin-sync --help` 里 `bundle` 两行（含 `--from-backup` 语义说明）；
   - 真 CLI 演示（`mktemp -d` 造数据根，写快照目录三份表与当前根另一版三份表）：`bundle <文件> --from-backup <码>`（rc=0、stdout 原文、`code <文件>` 配对码相同、`grep` 包内是快照内容不是当前根内容）、`--json`（单行八键、键顺序）、缺快照（rc=1、stdout 0 字节、stderr 原文、目标文件不存在）、非 6 位码/缺值/多余位置参数（rc=2、stdout 0 字节）、只有 `weights.tsv` 的快照导出后 `unbundle --code <码>` 进空根（`ls` 只有 `learning/weights.tsv`，`userdict.txt`/`learning/typos.tsv` 不存在）、不带 `--from-backup` 的 `bundle` 输出与改动前口径一致；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.84_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.84_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=92 pass=92 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.84)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.84`；`git diff --check` 无输出。
8. `## 4. 结论` 逐条核对上面 1–7 与 #1031 验收条目，写清每条对应 §3 哪段输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b218.md` 之外的文件；不改不带 `--from-backup` 时的 `bundle` 行为与输出；不改 `pack` / `unbundle` / `restore` 等其他子命令行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`bundle` 分派与从快照导出实现、4 条新 `--selftest` 断言。
- `VERSION` 第三位 +1（`0.3.83` → `0.3.84`，开工现读）。
- `docs/verification/b218.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `bundle --from-backup` 文本/JSON、`--from-backup=` 写法、缺快照/非法码/缺值/多余参数、只有 weights 的快照导出再 `unbundle` 的原始输出（含退出码与 stdout 字节数）；
  - `huixin-sync --selftest` 末行 `total=92 pass=92 fail=0`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b218.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
