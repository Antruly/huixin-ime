# 任务：b236——prune --quiet 只输出汇总（task-b236，Closes #1085）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync prune` 文本模式先逐份打印 `removed=<码>` 再打末行 `kept=<K> removed=<M>`，`--json` 模式带一长串 `removed` 数组；脚本只想看「留了几份、删了几份」时还得过滤前几行。本单给 `prune` 补 `--quiet`：文本只输出汇总行 `kept=<K> removed=<M>`，`--json --quiet` 只输出 `{"keep":N,"kept":K,"removed_count":M}`；退出码与错误路径不变。不带 `--quiet` 时文本与 JSON 输出逐字节不变。

## 已核实事实

- `origin/main` = `b54a559`（b235 已合，`VERSION=0.3.101`，`./build/huixin-sync --selftest` 末行为 `total=160 pass=160 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.102`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 164）。
- `tools/sync.cpp`（`origin/main` 行号；动手前按函数名/文案 grep 复核，合入后行号整体有位移）：
  - `usage()` 第 50 行起，`prune` 两行在第 73–74 行：第 73 行 `"  prune [--json] [--keep <N>] [--dry-run] [--data-dir <根>]\n"`，第 74 行说明。其它子命令行一律不动。
  - `runPrune` 定义在第 3125–3161 行：`int runPrune(int keep, const std::string &dataDir, bool hasDataDir, bool dryRun, bool json, std::ostream &out, std::ostream &err)`；函数内先 `keep <= 0` 退 2，再 `resolveRoot`，再 `pruneBackups(backupsDir, keep, dryRun, kept, removed, err)`；`json` 分支（第 3144–3156 行）输出 `{"keep":N,"kept":K,"removed":[...]}\n`；文本分支（第 3157–3160 行）逐份输出 `removed=<码>\n` 再末行 `kept=<K> removed=<M>\n`；恒返回 `kExitOk`。
  - `prune` 参数解析写在 `main()` 里（第 11870–11935 行 `if (command == "prune") { … }` 块），没有独立 dispatch 函数；块内解析 `--dry-run`、`--json`、`--keep <N>`/`--keep=<N>`、`--data-dir <根>`/`--data-dir=<根>`，其余参数 `usage(std::cerr)` 退 2，末行 `return runPrune(keep, dataDir, haveDataDir, dryRun, json, std::cout, std::cerr);`（第 11933–11934 行）。现有 `--keep` 合法性校验是「纯数字且 ≥1」，`--keep 0` 退 2。
  - 现有 prune 自检夹具：断言 26/27/28 在第 4197/4240/4269 行；断言 41「prune json 空根计数为零」在第 4634 行（`runPrune(3, root, true, false, true, out, err)` → `{"keep":3,"kept":0,"removed":[]}\n`）；断言 42「prune json 列出删除项」在第 4654 行（四份 `111111`–`444444` 快照按 `last_write_time` 递增，`runPrune(2, root, true, true, true, …)` dry-run 输出 `{"keep":2,"kept":2,"removed":["111111","222222"]}\n` 且四份都在；真实删除后 `111111`/`222222` 消失）。照着它写新夹具即可。
  - `selftest()` 从第 3300 行开始；最后一条断言（编号 160，`verify --quiet` 参数面）在第 11502–11591 行，之后第 11593 行 `std::filesystem::remove_all(work, ec);` 再打印 `total=`。新断言追加在 160 条之后、`remove_all` 之前。
- `pruneBackups` 只看「六位数字目录」按修改时间排序，不校验码（`--verify` 是 verify 子命令的事），所以夹具目录名用 `111111`–`444444` 即可。
- 现有 `./build/huixin-sync prune` 无快照根：退 0，文本输出 `kept=0 removed=0\n`，JSON 输出 `{"keep":3,"kept":0,"removed":[]}\n`，不建 `learning/backups`。

## 要做

1. `usage()` 第 73–74 行：用法行改为 `  prune [--json] [--keep <N>] [--dry-run] [--quiet] [--data-dir <根>]\n`，说明行在「--dry-run 只预览不删」之后补「--quiet 只输出汇总（文本一行 kept=… removed=…，JSON 用 removed_count 计数替代 removed 数组）」；其它子命令用法与说明不动。
2. `runPrune` 签名在 `err` 之后加 `bool quiet = false`（既有调用点保持默认行为）。`quiet` 只影响正常汇总输出，不影响 `keep <= 0` 退 2、`resolveRoot` 失败退 1、`pruneBackups` 失败退 1（stderr 与退出码均不变）：
   - 文本 + `quiet`：只输出一行 `kept=<K> removed=<M>\n`，不做任何逐份 `removed=` 行；
   - JSON + `quiet`：只输出一行 `{"keep":N,"kept":K,"removed_count":M}\n`，键序固定，不出现 `removed` 数组（不出现 `"removed":[`）；
   - 退出码与不 quiet 相同（成功恒退 0）。
3. 把 `main()` 第 11870–11935 行的 `if (command == "prune") { … }` 块抽成 `int dispatchPrune(int argc, char **argv, std::ostream &out, std::ostream &err)`（放在 `runPrune` 附近；`main` 里改为 `return dispatchPrune(argc, argv, std::cout, std::cerr);`），解析行为逐项不变，并新增：只认精确 `--quiet`（`--quiet=1` 仍走未知参数退 2），可重复（幂等），可与 `--json`、`--keep`、`--dry-run`、`--data-dir <根>`、`--data-dir=<根>` 任意组合。`out`/`err` 参数按现有风格输出，不直接碰 `std::cout`/`std::cerr`。
4. 不带 `--quiet` 时 `prune` 的文本与 JSON 输出、退出码逐字节不变。
5. `--selftest` 在现读基数上 +4 条（现为 160 → 164），夹具放 `work` 下独立子目录，断言必须真增 4 条 PASS：
   ① 文本 quiet + dry-run：造四份快照 `111111`–`444444`（按断言 42 的写法把 `last_write_time` 设为递增），调 `runPrune(2, root, true, true, false, out, err, true)`：退 0、stderr 空、输出恰为一行 `kept=2 removed=2\n`（不含 `removed=` 逐份行），四份目录都还在；
   ② JSON quiet 与不 quiet 对照：同夹具 `runPrune(2, root, true, true, true, out, err, true)` 输出恰为 `{"keep":2,"kept":2,"removed_count":2}\n` 且不含 `"removed":`；同夹具不 quiet `runPrune(2, root, true, true, true, out, err)` 输出恰为 `{"keep":2,"kept":2,"removed":["111111","222222"]}\n`；
   ③ 真实删除与空根：`runPrune(2, root, true, false, false, …)` quiet 文本退 0、输出 `kept=2 removed=2\n`、`111111`/`222222` 已被删且 `333333`/`444444` 仍在；另取空根 `runPrune(3, emptyRoot, true, false, true, out, err, true)` 退 0、输出 `{"keep":3,"kept":0,"removed_count":0}\n` 且不建 `learning/backups`；
   ④ 参数面（直接调 `dispatchPrune`，构造 argv 如 `{"huixin-sync", "prune", …}`）：`prune --quiet=1`、`prune --quiet --keep 0` 均退 2、stdout 零字节；`prune --quiet --quiet --dry-run --json --keep 4 --data-dir=<四份快照的根>` 退 0、stderr 空、输出单行 `{"keep":4,"kept":4,"removed_count":0}\n`；`prune --quiet --data-dir=<空根>` 退 0、输出 `kept=0 removed=0\n`。既有 160 条断言全部保持 PASS。
6. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.101` → `0.3.102`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b236.md` 之外的文件；不改其它子命令用法与行为；不带 `--quiet` 时 `prune` 输出逐字节不变；不改 `pruneBackups` 的删除规则与排序。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/sync.cpp` 的 `usage()` prune 两行、`runPrune` 的 `quiet` 参数与 quiet 输出、`dispatchPrune` 抽取与 `--quiet` 解析、4 条新 `--selftest` 断言（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（现为 `0.3.101` → `0.3.102`）。
- `docs/verification/b236.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b236.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `prune` 两行（含 `--quiet` 说明）；
  - 真 CLI 演示（`mktemp -d` 造数据根，造四份快照 `111111`–`444444` 并按修改时间递增）：`prune --dry-run`（逐份 `removed=` 加末行）与 `prune --dry-run --quiet` 的原文与行数、`prune --dry-run --json`（含 `removed` 数组）与 `prune --dry-run --json --quiet` 各一行原文、`prune --dry-run --quiet --json --keep 4` 一行原文；真实删除 `prune --keep 2 --quiet` 的退出码、输出与剩余目录；空根 `prune --quiet` 与 `prune --quiet --json` 的退出码与一行输出；`prune --quiet=1`、`prune --quiet --keep 0` 的退出码与 `wc -c` stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 sync 的 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)` 与 `PASS huixin-sync --version (huixin-sync <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–6 与 #1085 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b236.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
