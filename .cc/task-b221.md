# 任务：b221——huixin-sync pull --from-backup <配对码>|latest：直接从快照合并权重进当前数据根（task-b221，Closes #1040）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`pull` 只能吃导出文件，且必须给匹配的 6 位配对码；想拿 `learning/backups/` 里已有快照的权重合并回当前数据根，得先 `bundle --from-backup` 导出临时文件再 `pull`。本单让 `pull` 也能直接吃快照：`pull --from-backup <配对码>|latest`，读快照里的 `weights.tsv`、去掉注释与空行后交给现有 `importWeights` 合并进当前数据根。不带 `--from-backup` 时 `pull` 行为与输出不变。

## 已核实事实

- `origin/main` = `a550625`（b220 已合），`VERSION` = `0.3.86`（开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.87`），`tools/sync.cpp` 共 6880 行。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 58–59 行是 `pull` 两行：
    `  pull <导出文件> --code <6位> [--json] [--data-dir <根>] [--backup]`
    `                             验配对码后把权重合并进数据根；--backup 导入前先备份已有学习表；--json 输出单行 JSON`
  - `runPull` 第 399 行：签名 `int runPull(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool backup, bool json, std::ostream &out, std::ostream &err)`；先 `isSixDigits(code)` 否则 `usage(err)` 退 2；`loadExport(file, raw, body, reason, {kWeightsHeader})`；`digestOf(raw).code != code` 报 `配对码不匹配` 退 3；`resolveRoot` 后按需 `backupLearningTables`；`importWeights(root, body, stats, err)`；输出文本 `added=… merged=… bad=…`（`--backup` 多一行 `backup=learning/backups/<码>`）或 `--json` 单行 `{"added":…,"merged":…,"bad":…[,"backup":"…"]}`。
  - `importWeights` 第 343 行：`int importWeights(const std::string &root, const std::string &body, huixin::GlobalLearner::ImportStats &stats, std::ostream &err)`；`body` 每行一条权重（不带头行），`stats = learner.load(body)`。
  - `filterSectionLines` 第 493 行：`std::string filterSectionLines(std::string_view text, std::size_t &count)`，跳过空行与 `#` 开头行，其余各行补 `\n` 拼回。
  - 快照工具：`struct SnapshotEntry` 第 697 行；`collectSnapshots` 前置声明在第 705 行附近、定义在第 1601 行；返回按修改时间降序、同时间码字典序升序。参考 `runBundleFromBackup` 第 707 行与 `runDiffFromBackup` 第 1392 行的快照解析写法：`latest` 取 `.front().code`，目录不存在报 `备份不存在: learning/backups/<码>` 退 1。
  - `pull` 命令行分派在第 6513 行起：现有参数 `--code` / `--code=` / `--data-dir` / `--data-dir=` / `--backup` / `--json` 与位置参数文件；第 6554 行左右 `if (!haveFile || !haveCode || !isSixDigits(code))` 走 `usage(std::cerr)` 退 2，然后调 `runPull(...)`。可参照 b220 给 `diff` 加的 `runDiffCommand` 把解析与执行拆开（第 1466 行起）。
  - `--selftest` 现有 **100** 条断言（`grep -c 'harness.check(' tools/sync.cpp` = 100）；最后一条在 6448 行起，`std::filesystem::remove_all(work, ec)` 在 6461 行，随后打印 `total=…`。新断言追加在最后一条之后、`remove_all` 之前，总数 100 → 104。
  - 既有断言锁着文件模式 `pull`（正码导入、错码弃写、`--backup`、`--json` 等）与 `bundle`/`diff --from-backup`，改完必须全绿。
- `docs/verification/b220.md` 记录：`./build/huixin-sync --selftest` 末行 `total=100 pass=100 fail=0`；`scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`build/huixin-ime_0.3.86_amd64.deb`。

## 要做

1. `usage()` 第 58–59 行 `pull` 用法改成：
   `  pull <导出文件> --code <6位> | --from-backup <配对码>|latest [--json] [--data-dir <根>] [--backup]`
   说明行改成：`                             验配对码后把权重合并进数据根；--from-backup 直接从指定快照或修改时间最新一份合并权重，不读导出文件、不校验快照码、不能与 --backup 同用；--backup 导入前先备份已有学习表；--json 输出单行 JSON`。其余子命令用法不动。
2. `pull` 分派新增 `--from-backup <值>` 与 `--from-backup=<值>` 两种写法：
   - 取值允许 6 位数字或字面量 `latest`（区分大小写；`LATEST`、`latestx` 等非法值走 `usage(std::cerr)` 退 2、stdout 零字节）；缺值退 2。
   - 快照模式与文件模式互斥：给了 `--from-backup` 又给位置参数文件或 `--code`/`--code=` 一律 `usage` 退 2、stdout 零字节；`--from-backup` 与 `--backup` 同时给也退 2、stdout 零字节。
   - 不给 `--from-backup` 时纯文件模式行为、输出与现有断言不变。
3. 快照模式解析与导入（`--data-dir` 缺省规则与现有子命令一致，走 `resolveRoot`）：
   - 6 位码：目录不存在报 `备份不存在: learning/backups/<码>` 退 1。
   - `latest`：用 `collectSnapshots(root/learning/backups)` 取 `.front().code`；一个都没有（含目录不存在）报 `没有可合并的快照: learning/backups` 退 1。
   - 读 `learning/backups/<解析出的码>/weights.tsv`：文件不存在（含只有 userdict/typos 或空快照目录）报 `备份里没有权重表: learning/backups/<码>` 退 1；读失败（错误文案与 `readOptionalFile` 一致）退 1。
   - 以上错误一律退 1、stdout 零字节。**不**用 `verify` 的重算码逻辑，不比对目录名与内容摘要，不写快照目录。
   - 成功：`filterSectionLines` 取非注释非空行得到 `body`，调现有 `importWeights(root, body, stats, err)` 合并进当前数据根；输出与文件模式 `pull` 相同的文本或 `--json` 单行（三键，无 `backup` 键/行）；不追加 `userdict.txt`、`typos.tsv`。
4. `--selftest` 新增四条断言（夹具放 `work` 下独立子目录），总数 100 → 104：
   ① 文本模式：造一份 `learning/backups/111111/weights.tsv`（含头行、注释行、空行与 2–3 条权重）和内容不同的当前根；另写一份 `kWeightsHeader` + 同内容的导出文件并用 `code` 取码，`runPull` 文件模式进根 A、`pull --from-backup 111111`（走命令行分派）进根 B，两边 rc=0、stdout 逐字节相同、最终 `learning/weights.tsv` 字节相同；快照目录跑前后字节不变；
   ② `pull --from-backup latest --data-dir <根> --json`：stdout 单行、键序 `added`/`merged`/`bad`，数值与同夹具文本模式一致；`--from-backup=<6位码>` 等号写法认；不输出 `backup=`、不追加当前根的 `userdict.txt`/`typos.tsv`；
   ③ 错误分支：无 `learning/backups` 时 `--from-backup latest` rc=1、stdout 零字节、stderr 为 `没有可合并的快照: learning/backups\n`；`--from-backup 999999` rc=1、stderr 为 `备份不存在: learning/backups/999999\n`；快照目录只有 `userdict.txt`（无 `weights.tsv`）rc=1、stderr 为 `备份里没有权重表: learning/backups/<码>\n`；`--from-backup LATEST`、`--from-backup latestx`、`--from-backup` 缺值、同时给文件、同时给 `--code`、同时给 `--backup` 均 rc=2、stdout 零字节；
   ④ 只含 `weights.tsv` 的快照走 `--from-backup latest` 时，当前根没有的 `userdict.txt`/`typos.tsv` 不创建；`--from-backup <码>` 指定旧快照（mtime 较早）时取该码而不是最新一份（两快照内容不同，合并结果只含旧快照那几条）。
5. 新建 `docs/verification/b221.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。`## 3. 原始输出` 贴本分支真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b221.md`）；
   - `cat VERSION` → `0.3.87`；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=104 pass=104 fail=0`；
   - `./build/huixin-sync --help` 里 `pull` 两行（含 `--from-backup`、`latest` 与 `--backup` 互斥语义）；
   - 真 CLI 演示（`mktemp -d` 造数据根，写两份不同 mtime 的快照与当前根另一版三份表）：`pull --from-backup latest` 文本输出、与「写等价导出文件 + `pull <文件> --code <码>`」输出与结果 `weights.tsv` 对比一致；`--from-backup=<6位码> --json` 单行三键；无快照/不存在码/无权重表（rc=1、stdout 0 字节、stderr 原文）；`LATEST`/`latestx`/缺值/同时给文件/同时给 `--code`/同时给 `--backup`（rc=2、stdout 0 字节）；不带 `--from-backup` 的 `pull` 输出与口径不变；跑完快照目录与当前根 `userdict.txt`/`typos.tsv` 字节不变；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.87_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.87_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=104 pass=104 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.87)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.87`；`git diff --check` 无输出。
6. `## 4. 结论` 逐条核对上面 1–5 与 #1040 验收条目，写清每条对应 §3 哪段输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b221.md` 之外的文件；不改不带 `--from-backup` 时的 `pull` 行为与输出；不改 `bundle`/`unbundle`/`diff`/`restore`/`verify` 等其他子命令行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()` 与 `pull` 分派对 `--from-backup`/`latest` 的解析、快照合并实现（复用 `filterSectionLines` 与 `importWeights`）、4 条新 `--selftest` 断言。
- `VERSION` 第三位 +1（`0.3.86` → `0.3.87`，开工现读）。
- `docs/verification/b221.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `pull --from-backup latest` 文本/JSON、按码模式、与等价导出文件模式对照、无快照/不存在码/无权重表/非法值/缺值/模式冲突的原始输出（含退出码与 stdout 字节数）；
  - `huixin-sync --selftest` 末行 `total=104 pass=104 fail=0`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b221.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
