# 任务：b220——huixin-sync diff --from-backup <配对码>|latest：直接对照快照预览合并差异（task-b220，Closes #1037）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`diff` 只能读导出文件，且必须给匹配的 6 位码；想在看快照还原/合并前先预览会新增/变化多少条，得先用 `bundle --from-backup` 导一份临时文件。本单让 `diff` 也能直接吃快照：`diff --from-backup <配对码>|latest`，按与 `bundle --from-backup` 相同的段拼装口径对照当前数据根，输出与对同内容 bundle 文件跑 `diff` 逐字节一致。不带 `--from-backup` 时 `diff` 行为与输出不变。

## 已核实事实

- `origin/main` = `4ee6acd`（b219 已合），`VERSION` = `0.3.85`（开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.86`），`tools/sync.cpp` 共 6428 行。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 62–63 行是 `diff` 两行：
    `  diff <导出文件> --code <6位> [--json] [--data-dir <根>] [--list]`
    `                             验配对码后预览会新增/变化多少条，只读不写盘；--list 逐条列出明细；--json 输出单行 JSON`
  - `runDiff` 第 1244 行：签名 `int runDiff(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool list, bool json, std::ostream &out, std::ostream &err)`；先 `isSixDigits(code)`、`loadExport`、`digestOf(raw).code != code` 退 3，再 `resolveRoot`，然后按 `isBundleRaw(raw)` 解析三段（`parseBundleBody`）或纯权重，对照 `loadLocalWeightTables(root, …)` 与 `countSegmentAdded` 统计六项；文本一行六字段、JSON 六键、`--list` 明细格式都在 1350–1378 行附近；`return kExitOk` 前只读不写盘。
  - `runBundleFromBackup` 第 707 行：负责按 6 位码或 `latest` 读 `learning/backups/<码>/` 下 `weights.tsv`、`userdict.txt`、`typos.tsv`，用 `filterSectionLines`（第 493 行）拼出与 `bundle` 当前根同格式的 `content`（`kBundleHeader` + `## weights`/`## userdict`/`## typos`，第 761–786 行附近）再 `writeFileAtomic`；错误文案：`备份不存在: learning/backups/<码>`、`没有可导出的学习表: learning/backups/<码>`、`没有可导出的快照: learning/backups`，均退 1。
  - `collectSnapshots` 声明在第 703 行、实现在第 1435 行：扫 `learning/backups` 下 6 位数字子目录，按 `last_write_time` 降序、同时间码字典序升序；`bundle --from-backup latest`、`restore --latest`、`verify --latest` 都取 `.front().code`。
  - `diff` 命令行分派在第 6162 行起：现有参数 `--code` / `--code=` / `--data-dir` / `--data-dir=` / `--list` / `--json`，第 6193 行左右 `if (json && list)` 退 2，第 6197 行 `if (!haveFile || !haveCode || !isSixDigits(code))` 退 2，第 6204 行调 `runDiff(...)`。
  - `--selftest` 现有 **96** 条断言（`grep -c 'harness.check(' tools/sync.cpp` = 96）；最后一条在 5949 行起，`remove_all(work, ec)` 在 5959 行，随后打印 `total=…`。新断言追加在最后一条之后、`remove_all` 之前，总数 96 → 100。
  - 既有断言锁着 `diff` 文件模式（`--list`、`--json`、错码等）与 `bundle --from-backup` 输出，改完必须全绿。
- `docs/verification/b219.md` 记录：`./build/huixin-sync --selftest` 末行 `total=96 pass=96 fail=0`；`scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`build/huixin-ime_0.3.85_amd64.deb`。

## 要做

1. `usage()` 第 62–63 行 `diff` 用法改成：
   `  diff [<导出文件> --code <6位> | --from-backup <配对码>|latest] [--json] [--data-dir <根>] [--list]`
   说明行在 `验配对码后预览会新增/变化多少条，只读不写盘；` 后补 `--from-backup 直接对照指定快照或修改时间最新一份，不读导出文件、不校验快照码；`，保留 `--list`、`--json` 的说明，其余不动。
2. `diff` 分派新增 `--from-backup <值>` 与 `--from-backup=<值>` 两种写法：
   - 取值允许 6 位数字或字面量 `latest`（区分大小写；`LATEST`、`latestx` 等非法值走 `usage(std::cerr)` 退 2、stdout 零字节）；缺值退 2。
   - 文件模式与快照模式互斥：给了 `--from-backup` 又给位置参数文件或 `--code`/`--code=` 一律 `usage` 退 2；不给 `--from-backup` 时纯文件模式行为不变；`--json` 与 `--list` 同时给仍退 2。
3. 快照模式解析与报错（`--data-dir` 缺省规则与现有子命令一致，走 `resolveRoot`）：
   - 6 位码：目录不存在报 `备份不存在: learning/backups/<码>`；`latest` 用 `collectSnapshots(root/learning/backups)` 取 `.front().code`，一个都没有（含目录不存在）报 `没有可对照的快照: learning/backups`。
   - 读快照三份表（先判存在再读，读失败报错退 1），用与 `runBundleFromBackup` 相同的 `filterSectionLines` + 段头拼装口径构造三节内容；三份都没有报 `备份里没有学习表: learning/backups/<码>`。
   - 以上错误一律退 1、stdout 零字节。**不**用 `verify` 的重算码逻辑，不比对目录名与内容摘要。
   - 只读快照与当前数据根，不写任何文件；输出（文本一行六字段 / JSON 六键 / `--list` 明细）必须与「先用 `bundle --from-backup <码|latest>` 导出文件，再对同一数据根跑 `diff <文件> --code <导出码>`」逐字节一致。实现可抽公共函数（如按已解析内容做 diff），不要复制两份统计逻辑。
4. `--selftest` 新增四条断言（夹具放 `work` 下独立子目录），总数 96 → 100：
   ① 文本模式：造两份快照（如 `111111`/`222222`，后者 mtime 更新）与不同内容的当前根；`diff --from-backup latest` 输出与 `bundle --from-backup latest` 后 `diff <文件> --code <码>` 输出逐字节相同；`diff --from-backup 111111` 输出与按码 bundle 后 diff 相同；跑前后当前根文件字节不变、无新增文件；
   ② `diff --from-backup latest --json`：stdout 单行、键序 `weights_added`/`weights_changed`/`weights_same`/`weights_bad`/`userdict_added`/`typos_added`，数值与文件模式一致；
   ③ 错误分支：空/无 `learning/backups` 时 `--from-backup latest` rc=1、stdout 零字节、stderr 为 `没有可对照的快照: learning/backups\n`；`--from-backup 999999` rc=1、stderr 为 `备份不存在: learning/backups/999999\n`；空快照目录 rc=1、stderr 为 `备份里没有学习表: learning/backups/<码>\n`；`--from-backup LATEST`、`--from-backup latestx`、`--from-backup` 缺值、同时给文件、同时给 `--code` 均 rc=2、stdout 零字节；
   ④ `--list` 明细与按码 bundle 后 `diff --list` 逐字节一致；只有 `weights.tsv` 的快照走 `--from-backup 111111` 时 `userdict_added=0 typos_added=0`（不读当前根的 userdict/typos 段）。
5. 新建 `docs/verification/b220.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。`## 3. 原始输出` 贴本分支真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b220.md`）；
   - `cat VERSION` → `0.3.86`；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=100 pass=100 fail=0`；
   - `./build/huixin-sync --help` 里 `diff` 两行（含 `--from-backup` 与 `latest` 语义）；
   - 真 CLI 演示（`mktemp -d` 造数据根，写两份不同 mtime 的快照与当前根另一版三份表）：`diff --from-backup latest` 文本输出、与 `bundle --from-backup latest` + `diff <文件> --code <码>` 输出 `diff` 对比无差异；`--from-backup=<6位码> --json` 单行六键；`--list` 明细；空快照/不存在码/空快照目录（rc=1、stdout 0 字节、stderr 原文）；`LATEST`/`latestx`/缺值/同时给文件/同时给 `--code`（rc=2、stdout 0 字节）；不带 `--from-backup` 的 `diff` 输出与口径不变；跑完快照目录与当前根文件清单/字节不变；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.86_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.86_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=100 pass=100 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.86)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.86`；`git diff --check` 无输出。
6. `## 4. 结论` 逐条核对上面 1–5 与 #1037 验收条目，写清每条对应 §3 哪段输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b220.md` 之外的文件；不改不带 `--from-backup` 时的 `diff` 行为与输出；不改 `bundle`/`restore`/`verify` 等其他子命令行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`diff` 分派对 `--from-backup`/`latest` 的解析、快照对照实现（与 `runDiff` 共用统计逻辑）、4 条新 `--selftest` 断言。
- `VERSION` 第三位 +1（`0.3.85` → `0.3.86`，开工现读）。
- `docs/verification/b220.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `diff --from-backup latest` 文本/JSON/`--list`、与 `bundle`+`diff` 对照、按码模式、空快照/不存在码/空快照目录/非法值/缺值/模式冲突的原始输出（含退出码与 stdout 字节数）；
  - `huixin-sync --selftest` 末行 `total=100 pass=100 fail=0`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b220.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
