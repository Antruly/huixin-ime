# 任务：b237——backups --quiet 只输出备份数与最新码（task-b237，Closes #1088）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync backups` 文本模式逐行列出全部快照配对码，`--json` 模式带 `codes` 数组、`--detail` 再带 `items` 数组；脚本只想知道「现在有几份快照、最新一份是哪个码」时还得自己数行。本单给 `backups` 补 `--quiet`：文本只输出一行 `backups=<N> latest=<码|->`，JSON 只输出 `{"backups":N,"latest":"<码|->"}`（省略 `codes`；带 `--detail` 也不带 `items`）；退出码与错误路径不变。不带 `--quiet` 时输出逐字节不变。

## 已核实事实

- `origin/main` = `9009bf5`（b236 已合，`VERSION=0.3.102`，`./build/huixin-sync --selftest` 末行为 `total=164 pass=164 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.103`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 168）。
- `tools/sync.cpp`（`origin/main` 行号；动手前按函数名/文案 grep 复核，合入后行号整体有位移）：
  - `usage()` 里 `backups` 两行在第 67–68 行：第 67 行 `"  backups [--detail] [--json] [--data-dir <根>]\n"`，第 68 行说明以「列出 learning/backups/ 下的快照配对码（字典序）；--detail …；--json 输出单行 JSON」结尾。其它子命令行一律不动。
  - `runBackups` 定义在第 2596–2658 行：`int runBackups(const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err, bool detail = false)`。`resolveRoot` 失败退 1；`json` 分支（第 2606–2637 行）先按码字典序排好 `codes`，`latest = snapshots.empty() ? "-" : snapshots.front().code`，输出 `{"backups":N,"latest":"<码>","codes":[...]`，`detail` 时再追加 `,"items":[...]` 后收 `}\n`；文本分支（第 2638–2657 行）空快照直接返回 0 零输出，否则按码字典序逐行 `code` 或 `code files=<F> bytes=<B>`；恒返回 `kExitOk`。
  - `runBackupsCommand` 定义在第 2661–2689 行：解析 `--json`、`--detail`、`--data-dir <根>`/`--data-dir=<根>`，其余参数 `usage(err)` 退 2，末行 `return runBackups(dataDir, haveDataDir, json, out, err, detail);`（第 2688 行）。`backups` 没有独立 dispatch，`main()` 第 12057–12065 行收集参数后直接调 `runBackupsCommand(args, std::cout, std::cerr)`。
  - 现有 `backups` 自检夹具：断言 153 在第 11260 行（`--detail` 文本，`800001`/`800002` 两目录按 `last_write_time` 设新旧，`800002` 旧、`800001` 新，`abcde1` 非六位目录忽略）；断言 154 在第 11302 行（`--json --detail` 与不 detail 对照）；断言 155 在第 11365 行（空根：文本零字节、JSON 带空 `codes`/`items`）；断言 156 在第 11390 行（`--detail=1` 退 2 零字节、重复 `--detail` 幂等）。断言 156 结束于第 11418 行，之后第 11420 行起是 `// 157. verify --quiet …`。新断言编号接在最后一条 164（第 11821 行）之后；`selftest()` 里 `std::filesystem::remove_all(work, ec);` 在第 11895 行，新断言追加在 164 块之后、`remove_all` 之前。
- `collectSnapshots`（第 2501 行起）按 `last_write_time` 降序、同时间码字典序升序排，`latest` 取 `snapshots.front().code`；夹具靠 `last_write_time` 决定最新一份，跟目录名字典序无关。
- 现有 `./build/huixin-sync backups --quiet` 把 `--quiet` 当未知参数：`usage(std::cerr)` 退 2、stdout 零字节。

## 要做

1. `usage()` 第 67–68 行：用法行改为 `  backups [--detail] [--json] [--quiet] [--data-dir <根>]\n`，说明行在「--json 输出单行 JSON」之前补「--quiet 只输出汇总（文本一行 backups=… latest=…，JSON 省略 codes 数组，带 --detail 时也不带 items 数组）；」；其它子命令用法与说明不动。
2. `runBackups` 签名在 `detail` 之后加 `bool quiet = false`（既有调用点保持默认行为）。`quiet` 只影响正常汇总输出，不影响 `resolveRoot` 失败退 1（stderr 与退出码不变）：
   - 文本 + `quiet`：只输出一行 `backups=<N> latest=<码|->\n`，空根输出 `backups=0 latest=-\n`；不出现逐份配对码行，带 `detail` 也不出现 `files=`/`bytes=` 行；
   - JSON + `quiet`：只输出一行 `{"backups":N,"latest":"<码|->"}\n`，键序固定，不出现 `codes` 与 `items`（带 `detail` 也不出现）；
   - 退出码与不 quiet 相同（成功恒退 0）。
3. `runBackupsCommand` 解析新增：只认精确 `--quiet`（`--quiet=1` 仍走未知参数退 2、stdout 零字节），可重复（幂等），可与 `--detail`、`--json`、`--data-dir <根>`、`--data-dir=<根>` 任意组合；末行调用把 `quiet` 传给 `runBackups`。
4. 不带 `--quiet` 时 `backups` 的文本、`--detail` 文本、JSON、`--json --detail` 输出与退出码逐字节不变。
5. `--selftest` 在现读基数上 +4 条（现为 164 → 168），夹具放 `work` 下独立子目录，断言必须真增 4 条 PASS：
   ① 文本 quiet 与不 quiet 对照：造三份快照 `900001`/`900002`/`900003`（每份写 `weights.tsv`；用断言 153 的写法设 `last_write_time`，让 `900002` 最新、`900001` 次之、`900003` 最旧），调 `runBackups(root, true, false, out, err, false, true)`：退 0、stderr 空、输出恰为一行 `backups=3 latest=900002\n`；同夹具 `detail=true, quiet=true` 同样恰为这一行（不含 `files=`/`bytes=`）；不 quiet `runBackups(root, true, false, out, err)` 输出恰为 `900001\n900002\n900003\n`；
   ② JSON quiet 与不 quiet 对照：同夹具 `runBackups(root, true, true, out, err, false, true)` 输出恰为 `{"backups":3,"latest":"900002"}\n` 且不含 `"codes"`/`"items"`；`detail=true, quiet=true` 输出与之一致且不含 `"items"`；不 quiet JSON 输出恰为 `{"backups":3,"latest":"900002","codes":["900001","900002","900003"]}\n`；
   ③ 空根：`runBackups(emptyRoot, true, false, out, err, false, true)` 退 0、输出 `backups=0 latest=-\n`；`runBackups(emptyRoot, true, true, out, err, false, true)` 退 0、输出 `{"backups":0,"latest":"-"}\n`；两调用后 `learning/backups` 仍不存在；不 quiet 文本仍零字节；
   ④ 参数面（直接调 `runBackupsCommand`）：`{"--quiet=1"}` 退 2、stdout 零字节、stderr 非空；`{"--quiet", "--quiet", "--json", "--data-dir=<三份快照的根>"}` 退 0、stderr 空、输出恰为 `{"backups":3,"latest":"900002"}\n`；`{"--quiet", "--data-dir", <空根>}` 退 0、stderr 空、输出恰为 `backups=0 latest=-\n`。既有 164 条断言全部保持 PASS。
6. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.102` → `0.3.103`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b237.md` 之外的文件；不改其它子命令用法与行为；不改 `collectSnapshots` 排序与 `measureSnapshotStats` 口径；不带 `--quiet` 时 `backups` 输出逐字节不变。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/sync.cpp` 的 `usage()` backups 两行、`runBackups` 的 `quiet` 参数与 quiet 输出、`runBackupsCommand` 的 `--quiet` 解析、4 条新 `--selftest` 断言（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（现为 `0.3.102` → `0.3.103`）。
- `docs/verification/b237.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b237.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `backups` 两行（含 `--quiet` 说明）；
  - 真 CLI 演示（`mktemp -d` 造数据根与三份快照 `900001`/`900002`/`900003` 并按修改时间递增，让 `900002` 最新）：`backups`（逐行原文与行数）与 `backups --quiet`（一行原文）、`backups --detail` 与 `backups --detail --quiet` 的原文与行数、`backups --json` 与 `backups --json --quiet`、`backups --json --detail --quiet` 各一行原文；空根 `backups --quiet` 与 `backups --quiet --json` 的退出码与一行输出；`backups --quiet=1` 的退出码与 `wc -c` stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 sync 的 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)` 与 `PASS huixin-sync --version (huixin-sync <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–6 与 #1088 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b237.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
