# 任务：b228——status 补 userdict/typos 条数与最新快照校验 latest_ok（task-b228，Closes #1060）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync status` 目前只汇总权重条数、抑制条数与快照数，`latest` 只给码不校验。本单补上用户词库与敲错表的条数，以及最新快照的配对码校验位 `latest_ok`：文本与 `--json` 同步加字段、键顺序固定、全程只读，不带 `status` 以外子命令行为改动。

## 已核实事实

- `origin/main` = `c520d91`（b227 任务单已合；b227 代码 PR 若已合入，`VERSION` 会变成 `0.3.93`、`--selftest` 总数为 128 条）。开工先 `cat VERSION` 现读，在其基础上第三位 +1；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4。
- `tools/sync.cpp`（`origin/main`，b227 的改动集中在 `diff` 分支，以下行号会随其合并下移，动手前按函数名/文案 grep 定位）：
  - `usage()` 第 74–75 行是 `status` 的两行说明，现为 `status [--json] [--data-dir <根>]` 与「只读汇总权重条数、抑制条数与快照数（不写盘）；--json 输出单行 JSON」。
  - `runStatus` 在 `runPrune` 之后（第 2809 行起）：签名 `int runStatus(const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`；用 `loadLocalWeightTables(root, entries, suppressions)` 得权重/抑制条数，`collectSnapshots(root + "/learning/backups")` 得快照列表（`snapshots.front().code` 即最新一份，空则 `latest` 为 `-`）。
  - 现有文本输出四行 `weights=N\nsuppressions=N\nbackups=N\nlatest=...\n`；JSON 为 `{"weights":N,"suppressions":N,"backups":N,"latest":"..."}\n`。
  - `readOptionalFile(path, out, reason)`：文件不存在返回 true 且 `out` 为空，读不了返回 false、`reason` 为 `读不了: <path>`。
  - `filterSectionLines(text, count)`：段体只留非空且不以 `#` 开头的行，`count` 即条数（`pack`/`bundle`/`diff` 的 userdict/typos 计数同口径）。
  - `digestOf(material)` 返回 `PackageDigest`（字段 `.code` 为 6 位配对码）；`runVerify`/`runVerifyAll` 校验快照的口径是：按 `weights.tsv`、`userdict.txt`、`typos.tsv` 顺序拼接存在的表原始字节，一份表都没有则无码，否则 `digestOf(material).code == 目录名`。
- `--selftest` 现有 status 断言 4 条：`status 空根计数为零`、`status 权重与快照计数`、`status 根为空退 1`（这条不改）、`status --json 空根计数为零`、`status --json 权重与快照计数`（后两条 JSON；grep 文案定位，约第 3910–4050 行），其中 4 条带精确期望串，改字段后要同步更新。当前 `docs/verification/b226.md` 记录 `total=124`，b227 会到 128。

## 要做

1. `usage()` 的 `status` 两行改成含新字段的说明：`status [--json] [--data-dir <根>]` 下写「只读汇总权重、抑制、用户词库、敲错表条数与快照数，并校验最新快照配对码（latest_ok）；--json 输出单行 JSON」。其它子命令用法不动。
2. `runStatus`：
   - 新增读 `<root>/userdict.txt` 与 `<root>/learning/typos.tsv`（`readOptionalFile`）。读失败（非不存在）时 `err << reason << '\n'`、返回 `kExitFail`、stdout 零字节；文件不存在条数为 0。
   - 条数用 `filterSectionLines(raw, count)` 同口径：非空且不以 `#` 开头的行数。
   - 新增 `latest_ok`：`snapshots` 为空 → `false`；否则取 `snapshots.front().code` 对应目录，按 `weights.tsv`、`userdict.txt`、`typos.tsv` 顺序拼接存在的表原始字节，一份表都没有 → `false`，否则 `digestOf(material).code == 最新码` 为 `true`。读快照表的失败按空字节处理即可（与 `verify` 的 `readAll` 口径一致），不要因此退错。
   - 文本输出固定七行、顺序固定：`weights=N`、`suppressions=N`、`userdict=N`、`typos=N`、`backups=N`、`latest=<码|->`、`latest_ok=0|1`。
   - JSON 输出单行、键顺序固定：`{"weights":N,"suppressions":N,"userdict":N,"typos":N,"backups":N,"latest":"<码|->","latest_ok":true|false}\n`。
   - 全程只读：不建目录、不写文件；空根不创建 `learning/`；有数据时数据根与快照树前后逐字节不变。
3. 更新既有 4 条带期望串的 status 断言（空根文本、权重与快照文本、空根 JSON、权重与快照 JSON）为新格式；`status 根为空退 1` 与其它断言不动，空根断言仍要求不创建 `learning/`。
4. `--selftest` 在现读基数上 +4 条（b227 合并后为 128 → 132；若基数不是 128，以现读为准并写进文档），夹具放 `work` 下独立子目录：
   ① 文本新字段：造数据根含 weights（2 条权重 + 1 条抑制，照现有 status 夹具格式）、`userdict.txt`（含 `#` 注释行、空行与 2 条数据行）、`learning/typos.tsv`（含 1 条数据行）；造两份快照，最新一份目录名用 `digestOf(其 weights.tsv + userdict.txt + typos.tsv 原始字节).code` 生成（三表齐全且一致），较旧一份用别的码；断言 rc=0、stderr 空、输出恰为 `weights=2\nsuppressions=1\nuserdict=2\ntypos=1\nbackups=2\nlatest=<最新码>\nlatest_ok=1\n`、数据根与快照树前后 `snapshotRoot` 相等；
   ② 同夹具 `--json`：输出恰为 `{"weights":2,"suppressions":1,"userdict":2,"typos":1,"backups":2,"latest":"<最新码>","latest_ok":true}\n`，键顺序与布尔字面量精确比对，只读不变；
   ③ 篡改与无表快照：把最新快照的 `typos.tsv` 改一字节后同一根输出 `latest_ok=0` / JSON `false` 且其余计数不变；另造一份最新快照目录（码合法但目录里没有三份表），输出 `latest_ok=0` / `false`、`latest` 仍为该目录码；
   ④ 缺表计 0：只造 `learning/weights.tsv` 的根（无 `userdict.txt`、无 `learning/typos.tsv`、无快照）上跑文本与 `--json`，断言 `userdict=0`、`typos=0`、`latest_ok=0`/`false`、`latest=-`，rc=0、stderr 空、树不变。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b228.md` 之外的文件；不改 `status` 以外的子命令行为；不改 `status` 的 `--data-dir` 解析与 `找不到数据目录：给 --data-dir\n` 报错；不改 `backups`/`verify`/`diff` 等输出。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()` `status` 说明、`runStatus` 新字段与 `latest_ok` 计算、4 条新 `--selftest` 断言与 4 条旧断言期望串更新（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；b227 已合时应为 `0.3.93` → `0.3.94`）。
- `docs/verification/b228.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b228.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version`（两处一致）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `status` 两行（含 `latest_ok` 说明）；
  - 真 CLI 演示（`mktemp -d` 造数据根、三份表、两份快照，其中最新快照目录名由 `code` 子命令/实算配对码得出）：`status --data-dir <根>` 七行原文、`status --json --data-dir <根>` 单行原文；篡改最新快照一字节后 `status` 的 `latest_ok=0` 行；空根 `status` 七行且 `find <根>` 零条（未建 `learning/`）；`sha256sum`/`find` 清单证明只读；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)`、`PASS huixin-sync --version (huixin-sync <新版本>)`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–4 与 #1060 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b228.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
