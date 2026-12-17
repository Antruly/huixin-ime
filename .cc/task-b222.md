# 任务：b222——huixin-sync unbundle --from-backup <配对码>|latest：直接从快照整份导入三份表（task-b222，Closes #1043）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`unbundle` 只能吃导出文件，且必须给匹配的 6 位配对码；想把 `learning/backups/` 里已有快照整份导回当前数据根（权重合并 + 用户词库与敲错表追加），得先 `bundle --from-backup` 导出临时文件再 `unbundle`。本单让 `unbundle` 也能直接吃快照：`unbundle --from-backup <配对码>|latest`，读快照里的三份表，按 `filterSectionLines` 去注释与空行后分别交给现有 `importWeights` 与 `appendUniqueLines`，效果与对同内容 bundle 文件跑 `unbundle` 一致。不带 `--from-backup` 时 `unbundle` 行为与输出不变。

## 已核实事实

- `origin/main` = `4927039`（b221 已合），`VERSION` = `0.3.87`（开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.88`），`tools/sync.cpp` 共 7243 行。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 60–61 行是 `unbundle` 两行：
    `  unbundle <导出文件> --code <6位> [--json] [--data-dir <根>] [--backup]`
    `                             验配对码后合并权重并追加用户词库与敲错表；--backup 导入前先备份已有学习表；--json 输出单行 JSON`
  - `runUnbundle` 第 1124 行：签名 `int runUnbundle(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool backup, bool json, std::ostream &out, std::ostream &err)`；先 `isSixDigits(code)` 否则 `usage(err)` 退 2；`loadExport(file, raw, body, reason, {kBundleHeader})`；`digestOf(raw).code != code` 报 `配对码不匹配` 退 3；`resolveRoot` 后按需 `backupLearningTables(root, code, err)`；`parseBundleBody(body)` 后 `importWeights(root, sections.weights, stats, err)`、`appendUniqueLines(root/userdict.txt, sections.userdict, userdictAdded, err)`、`appendUniqueLines(root/learning/typos.tsv, sections.typos, typosAdded, err)`；文本输出 `weights_added=… weights_merged=… weights_bad=… userdict_added=… typos_added=…`（`--backup` 多一行 `backup=learning/backups/<码>`），`--json` 单行五键 `{"weights_added":…,"weights_merged":…,"weights_bad":…,"userdict_added":…,"typos_added":…}`（`--backup` 追加 `,"backup":"learning/backups/<码>"`）。
  - `appendUniqueLines` 第 1068 行：`int appendUniqueLines(const std::string &path, std::string_view segment, std::size_t &added, std::ostream &err)`；空段（`addition.empty()`）直接退 0、不建文件、不写盘。
  - `filterSectionLines` 第 493 行：`std::string filterSectionLines(std::string_view text, std::size_t &count)`，跳过空行与 `#` 开头行，其余各行补 `\n` 拼回。
  - 快照工具：`struct SnapshotEntry` 第 699 行附近；`collectSnapshots` 声明第 703 行、定义第 1743 行；返回按修改时间降序、同时间码字典序升序。参考 `runPullFromBackup` 第 707 行（b221 的 `--from-backup` 快照解析与错误文案：`没有可合并的快照: learning/backups`、`备份不存在: learning/backups/<码>`）与 `runBundleFromBackup` 第 849 行（三份表存在性检查、`readOptionalFile`、`filterSectionLines`；三份都没有报 `没有可导出的学习表: learning/backups/<码>`）。
  - `pull` 的命令行拆法参考：`runPullCommand` 第 770 行承接 `--from-backup`/`--from-backup=`/`--code`/`--data-dir`/`--backup`/`--json` 与位置参数，第 830 行左右做互斥与取值合法性判定；`main` 第 6917 行起把参数打包传给 `runPullCommand`。`unbundle` 分派现在在 `main` 第 6974 行起，直接解析参数并调 `runUnbundle`（无独立命令函数）。
  - `--selftest` 现有 **104** 条断言（`grep -c 'harness.check(' tools/sync.cpp` = 104）；最后一条在 6856 行起，`std::filesystem::remove_all(work, ec)` 在 6865 行，随后打印 `total=…`（6866 行）。新断言追加在最后一条之后、`remove_all` 之前，总数 104 → 108。
  - 既有断言锁着文件模式 `unbundle`（正码导入、重复不新增、错码零写入、`--backup`、`--json` 等），改完必须全绿。
- `docs/verification/b221.md` 记录：`./build/huixin-sync --selftest` 末行 `total=104 pass=104 fail=0`；`scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`build/huixin-ime_0.3.87_amd64.deb`。

## 要做

1. `usage()` 第 60–61 行 `unbundle` 改成：
   `  unbundle <导出文件> --code <6位> | --from-backup <配对码>|latest [--json] [--data-dir <根>] [--backup]`
   说明行改成：`                             验配对码后合并权重并追加用户词库与敲错表；--from-backup 直接从指定快照或修改时间最新一份整份导入，不读导出文件、不校验快照码、不能与 --backup 同用；--backup 导入前先备份已有学习表；--json 输出单行 JSON`。其余子命令用法不动。
2. 把 `unbundle` 的参数解析拆成 `runUnbundleCommand(const std::vector<std::string> &args, std::ostream &out, std::ostream &err)`（照 `runPullCommand` 写法），`main` 的 `unbundle` 分支与自检共用；新增 `--from-backup <值>` 与 `--from-backup=<值>` 两种写法：
   - 取值允许 6 位数字或字面量 `latest`（区分大小写；`LATEST`、`latestx` 等非法值走 `usage(err)` 退 2、stdout 零字节）；缺值退 2。
   - 快照模式与文件模式互斥：给了 `--from-backup` 又给位置参数文件或 `--code`/`--code=` 一律 `usage` 退 2、stdout 零字节；`--from-backup` 与 `--backup` 同时给也退 2、stdout 零字节。
   - 不给 `--from-backup` 时纯文件模式行为、输出与现有断言不变。
3. 新增 `runUnbundleFromBackup`（签名自定，风格同 `runPullFromBackup`）做快照模式解析与导入（`--data-dir` 缺省规则与现有子命令一致，走 `resolveRoot`）：
   - 6 位码：目录不存在报 `备份不存在: learning/backups/<码>` 退 1。
   - `latest`：用 `collectSnapshots(root/learning/backups)` 取 `.front().code`；一个都没有（含目录不存在）报 `没有可导入的快照: learning/backups` 退 1。
   - 快照目录下 `weights.tsv`、`userdict.txt`、`typos.tsv` 一个都不存在（空目录或只剩别的文件）报 `没有可导入的学习表: learning/backups/<码>` 退 1；存在性检查出错与读失败错误文案与 `runBundleFromBackup` / `readOptionalFile` 一致，退 1。
   - 以上错误一律退 1、stdout 零字节。**不**用 `verify` 的重算码逻辑，不比对目录名与内容摘要，不写快照目录。
   - 成功：三份表各自用 `filterSectionLines` 去注释与空行（缺哪份当空串）；权重交现有 `importWeights(root, body, stats, err)`，用户词库交 `appendUniqueLines(root + "/userdict.txt", …)`，敲错表交 `appendUniqueLines(root + "/learning/typos.tsv", …)`；输出与文件模式 `unbundle` 相同的文本或 `--json` 单行（五键，无 `backup` 键/行）。快照里只有 `weights.tsv` 时，空的用户词库/敲错表段不得创建当前根缺失的 `userdict.txt`/`learning/typos.tsv`。
4. `--selftest` 新增四条断言（夹具放 `work` 下独立子目录），总数 104 → 108：
   ① 文本模式等价：造一份 `learning/backups/111111/` 快照含三份表（weights 含头行、注释、空行与 2–3 条权重；userdict 含注释、空行、1–2 条新行；typos 含注释与 1–2 条新行）和内容不同的当前根；先用 `runBundleFromBackup` 把该快照导出成文件拿真实配对码，`runUnbundle` 文件模式进根 A；`runUnbundleCommand({"--from-backup","111111","--data-dir",<根B>}, …)` 进根 B；两边 rc=0、stdout 逐字节相同、最终根 A 与根 B 的 `learning/weights.tsv`/`userdict.txt`/`learning/typos.tsv` 逐字节相同；快照目录跑前后字节不变；
   ② `unbundle --from-backup latest --data-dir <根> --json`：stdout 单行、键序 `weights_added`/`weights_merged`/`weights_bad`/`userdict_added`/`typos_added`，数值与同夹具文本模式一致；`--from-backup=<6位码>` 等号写法认；不输出 `backup=`、JSON 无 `backup` 键；
   ③ 错误分支：无 `learning/backups` 时 `--from-backup latest` rc=1、stdout 零字节、stderr 为 `没有可导入的快照: learning/backups\n`；`--from-backup 999999` rc=1、stderr 为 `备份不存在: learning/backups/999999\n`；空快照目录（或只含无关文件）rc=1、stderr 为 `没有可导入的学习表: learning/backups/<码>\n`；`--from-backup LATEST`、`--from-backup latestx`、`--from-backup` 缺值、同时给文件、同时给 `--code`、同时给 `--backup` 均 rc=2、stdout 零字节；
   ④ 只含 `weights.tsv` 的快照走 `--from-backup latest` 时，当前根没有的 `userdict.txt`/`learning/typos.tsv` 不创建；`--from-backup <码>` 指定旧快照（mtime 较早）时取该码而不是最新一份（两快照三份表内容不同，合并结果只含旧快照那几条）。
5. 新建 `docs/verification/b222.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。`## 3. 原始输出` 贴本分支真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b222.md`）；
   - `cat VERSION` → `0.3.88`；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=108 pass=108 fail=0`；
   - `./build/huixin-sync --help` 里 `unbundle` 两行（含 `--from-backup`、`latest` 与 `--backup` 互斥语义）；
   - 真 CLI 演示（`mktemp -d` 造数据根，写两份不同 mtime 的快照与当前根另一版三份表）：`bundle <文件> --from-backup latest` 导出再用 `unbundle <文件> --code <码>` 进根 A，与 `unbundle --from-backup latest` 进根 B 对比（rc=0、stdout 原文、三份表逐字节相同、快照目录未变）；`--from-backup=<6位码> --json` 单行五键；无快照/不存在码/空快照目录（rc=1、stdout 0 字节、stderr 原文）；`LATEST`/`latestx`/缺值/同时给文件/同时给 `--code`/同时给 `--backup`（rc=2、stdout 0 字节）；不带 `--from-backup` 的 `unbundle` 输出与口径不变；仅权重快照不创建旁表；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.88_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.88_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=108 pass=108 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.88)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.88`；`git diff --check` 无输出。
6. `## 4. 结论` 逐条核对上面 1–5 与 #1043 验收条目，写清每条对应 §3 哪段输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b222.md` 之外的文件；不改不带 `--from-backup` 时的 `unbundle` 行为与输出；不改 `pull`/`bundle`/`diff`/`restore`/`verify` 等其他子命令行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`runUnbundleCommand` 参数解析、`runUnbundleFromBackup` 快照整份导入实现（复用 `filterSectionLines`、`importWeights`、`appendUniqueLines`）、4 条新 `--selftest` 断言。
- `VERSION` 第三位 +1（`0.3.87` → `0.3.88`，开工现读）。
- `docs/verification/b222.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `unbundle --from-backup latest` 文本/JSON、按码模式、与「`bundle --from-backup` 导出 + `unbundle --code`」对照、无快照/不存在码/空快照目录/非法值/缺值/模式冲突的原始输出（含退出码与 stdout 字节数）；
  - `huixin-sync --selftest` 末行 `total=108 pass=108 fail=0`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b222.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
