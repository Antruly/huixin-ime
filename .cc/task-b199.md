# 任务：huixin-sync prune --dry-run——只预览要删哪些快照（task-b199，Closes #971）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`prune` 会直接删掉旧快照，多设备运维时想先看会删哪些配对码、会留几份，只能先复制数据根或赌一把。本单给 `prune` 加 `--dry-run`：筛选、排序、输出文案与真删完全一致，只是不落盘、不删目录；不带开关时行为与输出逐字节不变。

## 已核实事实

均在 `origin/main 071269c`（`VERSION=0.3.64`，`tools/sync.cpp` 共 2954 行）上确认：

- `usage()` 在 `:49`，到 `:74` 结束。`prune` 两行在 `:68-:69`：`  prune [--keep <N>] [--data-dir <根>]\n` 与 `                             按快照修改时间只留最近 N 份快照（默认 3），其余删除\n`；`status` 两行 `:70-:71`，`--data-dir <目录>` 行 `:72`、退出码行 `:73`。
- `runPrune(int keep, const std::string &dataDir, bool hasDataDir, std::ostream &out, std::ostream &err)` 在 `:1224-:1293`：`keep <= 0` 先 `usage(err)` 退 `kExitUsage`；`resolveRoot` 空根退 `kExitFail`；`learning/backups` 不存在或读不了 → 输出 `kept=0 removed=0\n` 退 `kExitOk`（不建目录）；否则收集 `is_directory` 且 `isSixDigits(name)` 的直接子条目，时间读失败按 `file_time_type::min()`，排序「修改时间降序、同时间配对码升序」，`keepCount = min(snapshots.size(), keep)`。
- 删除循环在 `:1277-:1286`：对 `snapshots[i]`（`i = keepCount … snapshots.size()-1`）调 `std::filesystem::remove_all(backupsDir / code, removeEc)`，失败写 `删除失败: learning/backups/<code>` 到 `err` 并退 `kExitFail`，成功 `removed.push_back(code)`。之后 `std::sort(removed.begin(), removed.end())`（`:1287`），逐码输出 `removed=<配对码>\n`（`:1288-:1290`），末行 `kept=<keepCount> removed=<removed.size()>\n`（`:1291`），返回 `kExitOk`。
- `selftest()` 从 `:1430` 起，现有 **34** 条断言（`harness.check` 共 34 处）。`runPrune` 现有 5 个调用点，全在自检里：`:2334`（断言 26，prune 保留最新三份）、`:2362`（断言 27，prune 跳过非快照条目）、`:2386`（断言 28，prune 空根无目录）、`:2404` 与 `:2407`（断言 29，prune keep 非正退 2）。断言 34 的块在 `:2528-:2558`，之后 `:2560` 是 `std::filesystem::remove_all(work, ec);`，`:2561-:2562` 打 `total=… pass=… fail=…`；`remove_all` 前是追加新断言的落点。
- `main()` 的 `prune` 分派在 `:2868-:2926`：`int keep = 3; bool haveDataDir = false; std::string dataDir;`，循环认 `--keep <N>` / `--keep=<N>` / `--data-dir <根>` / `--data-dir=<根>`，其他参数 `usage(std::cerr)` 退 `kExitUsage`；keep 必须为正整数（空、非数字、≤0 → usage 退 2）；`:2925` 是 `return runPrune(keep, dataDir, haveDataDir, std::cout, std::cerr);`。
- 夹具写法可照断言 26（`:2309` 起）：用 `writeAll(dir + "/weights.tsv", …)` 造快照目录，修改时间用固定基准 `file_time_type` + 小时偏移（不读 `now()`），`snapshotRoot(root)` 取整棵树的路径+内容快照对比「没被改动」。
- b198 验收文档（`docs/verification/b198.md`）记录：`./build/huixin-sync --selftest` 末行 `total=34 pass=34 fail=0`；`scripts/check-cli-selftest.sh` 里 sync 一行为 `PASS huixin-sync --selftest (total=34 pass=34 fail=0)`、整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 34 → 36，`check-cli-selftest.sh` 的整份计数仍是 36，`check-deb.sh` 仍是 39。
- CI `version-bump` 对 `tools/` 不强制，但仓库惯例每个进 main 的 PR 第三位 +1（`0.3.64` → `0.3.65`）。

## 要做

1. `usage()`：把 `:68-:69` 两行改成（其余行与退出码行原样不动）：
   - `  prune [--keep <N>] [--dry-run] [--data-dir <根>]\n`
   - `                             按快照修改时间只留最近 N 份快照（默认 3），其余删除；--dry-run 只预览不删\n`
2. `runPrune` 加 `bool dryRun` 形参，放在 `hasDataDir` 之后、`out` 之前：
   `int runPrune(int keep, const std::string &dataDir, bool hasDataDir, bool dryRun, std::ostream &out, std::ostream &err)`。
   - 参数校验（`keep <= 0`）、`resolveRoot`、目录缺失输出 `kept=0 removed=0`（不建目录）、扫描/排序/`keepCount` 计算、输出顺序与文案完全照旧。
   - `dryRun == true`：选出将被删的 `removed` 列表（即 `snapshots[keepCount..]` 的配对码），**不调用 `remove_all`**、不改任何目录或文件、不产生「删除失败」；照样排序后输出 `removed=<码>` 行与末行 `kept=<keepCount> removed=<removed.size()>`，返回 `kExitOk`。
   - `dryRun == false`：原样执行删除循环与 `删除失败: learning/backups/<code>` 错误路径，输出与退出码逐字节不变。
3. `main()` 的 `prune` 分派（`:2868-:2926`）：加 `bool dryRun = false;`，参数循环认 `--dry-run`（任意位置、重复出现照常接受）置真；`--keep` / `--data-dir` 及其校验照旧；其他任何参数（含 `--dry-run=1`）仍 `usage(std::cerr)` 退 `kExitUsage`。最后调用 `runPrune(keep, dataDir, haveDataDir, dryRun, std::cout, std::cerr)`。别的子命令分派一律不动。
4. `selftest()`：
   - 现有 5 个 `runPrune` 调用点（`:2334`、`:2362`、`:2386`、`:2404`、`:2407`）各补一个 `false` 形参，断言名与期望文本一字不改。
   - 在断言 34 的块之后、`std::filesystem::remove_all(work, ec);` 之前追加 2 条断言（总数 34 → 36，末行应为 `total=36 pass=36 fail=0`）：
     - 第 35 条 `prune dry-run 只预览不删除`：新根 `pruneDryRoot`（`work + "/prune-dry-root"`），在 `pruneDryRoot + "/learning/backups"` 下造四个快照目录 `111111`、`222222`、`333333`、`444444`，每个用 `writeAll` 写一份 `weights.tsv`（内容随意），修改时间用固定基准设成 `111111` = base + 0h、`222222` = base + 1h、`333333` = base + 2h、`444444` = base + 3h（与断言 26 同写法）；先取 `before = snapshotRoot(pruneDryRoot)`，调 `runPrune(2, pruneDryRoot, true, true, out, err)`，再取 `after`；断言 `rc == kExitOk`、`err` 为空、`out == "removed=111111\nremoved=222222\nkept=2 removed=2\n"`、`before == after`（目录与文件一个字节没动）。断言名 `prune dry-run 只预览不删除`，detail 贴 rc/out/err/same。
     - 第 36 条 `prune dry-run 结果与真删一致`：接着同一个 `pruneDryRoot`，调 `runPrune(2, pruneDryRoot, true, false, realOut, realErr)`；断言 `rc == kExitOk`、`realErr` 为空、`realOut.str() == "removed=111111\nremoved=222222\nkept=2 removed=2\n"`、`exists(pruneDryRoot + "/learning/backups/333333")` 与 `.../444444` 为真、`.../111111` 与 `.../222222` 为假。断言名 `prune dry-run 结果与真删一致`，detail 贴 rc/realOut/realErr 与四个 exists 结果。
   - 不改已有断言的期望文本，不改 `Harness`。
5. `VERSION` 写 `0.3.65`。
6. 新建 `docs/verification/b199.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b199.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=36 pass=36 fail=0`）；
   - `./build/huixin-sync --help` 完整输出（含新的 `prune [--keep <N>] [--dry-run]` 两行）；
   - 真 CLI 演示（`/tmp` 下造根）：造根 `<根>/learning/backups/{111111,222222,333333,444444}`（各放一份 `weights.tsv`，`touch -d` 给 `444444` 最新、`111111` 最旧）→ `prune --dry-run --keep 2 --data-dir <根>` 贴三行原文与退出码 0，紧接 `ls <根>/learning/backups` 证明四份都还在；再跑 `prune --keep 2 --data-dir <根>` 贴三行原文与退出码 0，`ls` 只剩 `333333` 与 `444444`；另测 `prune --dry-run --keep 0 --data-dir <根>` 贴退出码 2、stdout 0 字节，`prune --dry-run --data-dir=` 贴退出码 1、stderr 原文 `找不到数据目录：给 --data-dir`、stdout 0 字节，`prune --dry-run --data-dir <根> bogus` 贴退出码 2、stdout 0 字节；不存在 backups 的空根 `prune --dry-run --data-dir <空根>` 贴 `kept=0 removed=0`、退出码 0，并 `ls -a <空根>` 证明没有建出 `learning`；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.65_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.65_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=36 pass=36 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
7. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.65`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b199.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改不带 `--dry-run` 时 `prune` 的任何输出字节与退出码；不改其他子命令（`pull` / `unbundle` / `diff` / `pack` / `bundle` / `backups` / `restore` / `status` / `code`）的输出格式、参数与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现 `/home/<用户>/.` 这类家目录点目录绝对路径。

## 交付物

- `tools/sync.cpp` 的 `prune --dry-run` 实现与 2 条新 selftest 断言（总数 36）；`VERSION` 0.3.65。
- `docs/verification/b199.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 上面第 6 条列的全部原始输出；
  - `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 6 次。前 10 分钟先建 `docs/verification/b199.md` 骨架，第 8 次 Bash 之前必须改过 `tools/sync.cpp`。

**第 10 分钟前先建 `docs/verification/b199.md` 骨架**（节标题 + 口径写满），
再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
