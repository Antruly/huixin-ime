# 任务：b238——status --quiet 只输出一行汇总（task-b238，Closes #1091）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync status` 文本模式逐行输出七个字段（`weights=` / `suppressions=` / `userdict=` / `typos=` / `backups=` / `latest=` / `latest_ok=`），脚本只想取一行汇总时还得拼七行。本单给 `status` 补 `--quiet`：文本只输出一行 `weights=<W> suppressions=<S> userdict=<U> typos=<T> backups=<N> latest=<码|-> latest_ok=<0|1>`；`--json` 输出与不带 `--quiet` 时逐字节一致；`--strict` 与错误路径的退出码不变。不带 `--quiet` 时输出逐字节不变。同时把 `status` 的参数解析从 `main()` 抽成 `runStatusCommand()`，便于自检直接测参数面。

## 已核实事实

- `origin/main` = `6bc9f24`（b237 已合，`VERSION=0.3.103`，`./build/huixin-sync --selftest` 末行为 `total=168 pass=168 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.104`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 172）。
- `tools/sync.cpp`（`origin/main` 行号；动手前按函数名/文案 grep 复核，合入后行号整体有位移）：
  - `usage()` 里 `status` 两行在第 75–76 行：第 75 行 `"  status [--json] [--strict] [--data-dir <根>]\\n"`，第 76 行说明以「…并校验最新快照配对码（latest_ok）；--json 输出单行 JSON；--strict 在 latest_ok 为假时退 3（输出照常不变）」结尾。其它子命令行一律不动。
  - `runStatus` 定义在第 3257–3330 行：`int runStatus(const std::string &dataDir, bool hasDataDir, bool json, bool strict, std::ostream &out, std::ostream &err)`。`resolveRoot` 失败退 1；`json` 分支输出一行 `{"weights":W,"suppressions":S,"userdict":U,"typos":T,"backups":N,"latest":"<码|->","latest_ok":true|false}\n`；文本分支输出七行 `weights=W\nsuppressions=S\nuserdict=U\ntypos=T\nbackups=N\nlatest=<码|->\nlatest_ok=0|1\n`；末尾 `if (strict && !latestOk) return kExitMismatch;`，否则 `kExitOk`。
  - `status` 参数解析目前写在 `main()` 里，第 12385–12414 行 `if (command == "status") { … }` 块：解析 `--json`、`--strict`、`--data-dir <根>`/`--data-dir=<根>`，其余参数 `usage(std::cerr)` 退 2，末行 `return runStatus(dataDir, haveDataDir, json, strict, std::cout, std::cerr);`（第 12412–12413 行）。`diff`/`backups` 已有同型 `runDiffCommand` / `runBackupsCommand`（第 2338 / 2673 行）可照着写。
  - 现有 `status` 自检断言：30–34 在第 4406–4540 行附近（空根 / 计数 / 退 1 / `--json`）；129–132 在第 9479–9600 行附近（文本七行、`--json` 键序、篡改快照 `latest_ok=0`、无表快照）。夹具写法：`learning/weights.tsv` 用 `kWeightsHeader` + 两行正向（`nihao`/`shijie`，`select`）+ 一行抑制（`nihao\t你号\t…\tsuppress\t0`），`userdict.txt` 两行（`会心`/`世界`），`learning/typos.tsv` 一行（`huixn\t会心`），快照目录 `learning/backups/<newCode>/` 放 `weights.tsv`/`userdict.txt`/`typos.tsv`，另放一份 `oldCode` 快照并把 `last_write_time` 设旧、`newCode` 设新。
  - `selftest()` 最后一条断言（编号 168）在第 12055–12102 行，第 12105 行 `std::filesystem::remove_all(work, ec);`，第 12106 行打印 `total=`。新断言追加在 168 块之后、`remove_all` 之前。
- 现有 `./build/huixin-sync status --quiet` 把 `--quiet` 当未知参数：`usage(std::cerr)` 退 2、stdout 零字节。
- `./build/huixin-sync status` 空根（不存在的数据根）输出七行全 0 且 `latest=-`、`latest_ok=0`，退 0；`--strict` 退 3。

## 要做

1. `usage()` 第 75–76 行：用法行改为 `  status [--json] [--strict] [--quiet] [--data-dir <根>]\\n`，说明末尾（`--strict …（输出照常不变）` 之后）补「；--quiet 只输出汇总（文本一行 weights=… suppressions=… userdict=… typos=… backups=… latest=… latest_ok=0|1）」；其它子命令用法与说明不动。
2. `runStatus` 签名在 `err` 之后加 `bool quiet = false`（既有调用点保持默认行为）。`quiet` 只影响文本（非 `json`）正常输出，不影响 `resolveRoot` 失败退 1、`--strict` 退 3：
   - 文本 + `quiet`：只输出一行 `weights=<W> suppressions=<S> userdict=<U> typos=<T> backups=<N> latest=<码|-> latest_ok=<0|1>\\n`（字段顺序固定，`latest_ok` 用 `0`/`1`，空根为 `weights=0 suppressions=0 userdict=0 typos=0 backups=0 latest=- latest_ok=0`）；
   - `json` + `quiet`：输出与不带 `quiet` 的 `json` 逐字节一致（本就是单行 JSON，不受 `quiet` 影响）；
   - 不带 `quiet`：文本七行与 JSON 输出逐字节不变；
   - `strict` 判定与退出码不变（`latestOk` 为假仍退 3，且照常输出上述文本/JSON）。
3. 新增 `int runStatusCommand(const std::vector<std::string> &args, std::ostream &out, std::ostream &err)`（放在 `runStatus` 之后、`main()` 之前），解析 `--json`、`--strict`、`--quiet`、`--data-dir <根>`/`--data-dir=<根>`，其余参数（含 `--quiet=1`）`usage(err)` 退 2；`--quiet` 只认精确字面量、可重复（幂等）、顺序不限；调 `runStatus(dataDir, haveDataDir, json, strict, out, err, quiet)`。`main()` 的 `status` 块改为收集 `argv[2..]` 后 `return runStatusCommand(args, std::cout, std::cerr);`，行为不变。
4. `--selftest` 在现读基数上 +4 条（现为 168 → 172），夹具放 `work` 下独立子目录，断言必须真增 4 条 PASS：
   ① 文本 quiet 与非 quiet 对照（含空根）：造一份与断言 129 同形的根（`weights=2 suppressions=1 userdict=2 typos=1 backups=2 latest=<码> latest_ok=1`）：`runStatus(root, true, false, false, out, err, true)` 退 0、stderr 空、输出恰为一行 `weights=2 suppressions=1 userdict=2 typos=1 backups=2 latest=<码> latest_ok=1\\n`；同夹具不 quiet 输出恰为原来七行；空根 `runStatus(emptyRoot, true, false, false, out, err, true)` 退 0、输出恰为 `weights=0 suppressions=0 userdict=0 typos=0 backups=0 latest=- latest_ok=0\\n`；
   ② JSON 不受 quiet 影响：同夹具 `runStatus(root, true, true, false, out, err, true)` 退 0、stderr 空、输出恰为 `{"weights":2,"suppressions":1,"userdict":2,"typos":1,"backups":2,"latest":"<码>","latest_ok":true}\\n` 且与不 quiet 的 JSON 逐字节相同；`runStatus(root, true, false, true, out, err, true)`（strict + quiet，latest_ok 为真）退 0；
   ③ strict + 篡改快照与空根：造 `badRoot`：`learning/backups/700001/weights.tsv` 内容与目录名不匹配（`latest_ok=0`、`backups=1`、`latest=700001`）：`runStatus(badRoot, true, false, true, out, err, true)` 退 3（`kExitMismatch`）、stderr 空、输出恰为一行 `weights=0 suppressions=0 userdict=0 typos=0 backups=1 latest=700001 latest_ok=0\\n`；不 quiet 输出恰为同值七行 `latest_ok=0`；`runStatus(badRoot, true, false, false, out, err, true)`（不带 strict）退 0 且同一行；空根 strict + quiet 退 3、输出 `weights=0 … latest=- latest_ok=0\\n`；
   ④ 参数面（直接调 `runStatusCommand`）：`{"--quiet=1"}` 退 2、stdout 零字节、stderr 非空；`{"--quiet","--quiet","--json","--data-dir=<好根>"}` 退 0、stderr 空、输出恰为上面那行 JSON；`{"--quiet","--data-dir",<空根>}` 退 0、stderr 空、输出恰为空根一行文本；`{"--quiet","--data-dir"}` 退 2、stdout 零字节；`{"--strict","--quiet","--data-dir=<badRoot>"}` 退 3、stdout 恰为 bad 一行文本。既有 168 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.103` → `0.3.104`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b238.md` 之外的文件；不改其它子命令用法与行为；不改 `runStatus` 的计数口径与 `latest_ok` 计算；不带 `--quiet` 时 `status` 输出逐字节不变。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/sync.cpp` 的 `usage()` status 两行、`runStatus` 的 `quiet` 参数与 quiet 输出、`runStatusCommand` 抽取与 `--quiet` 解析、`main()` status 块改调 `runStatusCommand`、4 条新 `--selftest` 断言（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（现为 `0.3.103` → `0.3.104`）。
- `docs/verification/b238.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b238.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `status` 两行（含 `--quiet` 说明）；
  - 真 CLI 演示（`mktemp -d` 造数据根与一份合法快照，或空根）：`status` 七行原文；`status --quiet` 一行原文；`status --json` 与 `status --json --quiet` 各一行原文且逐字节相同（可用 `cmp`/`diff` 输出）；空根 `status --quiet` 与 `status --json` 一行原文；空根（无快照）`status --strict --quiet` 的退出码与一行输出；`status --quiet=1` 的退出码与 `wc -c` stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 sync 的 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)` 与 `PASS huixin-sync --version (huixin-sync <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1091 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b238.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
