# 任务：huixin-sync restore --dry-run——还原前先预览会覆盖哪几份表（task-b200，Closes #974）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`restore` 会把快照里的学习表直接覆盖回数据根。合错快照时想先看会覆盖哪几份表、总份数是多少，只能先整份复制数据根或赌一把。本单给 `restore` 加 `--dry-run`：校验、扫描与输出文案与真还原完全一致，只是不建目录、不复制、不改任何字节；不带开关时行为与输出逐字节不变。

## 已核实事实

均在 `origin/main 47806ca`（`VERSION=0.3.65`，`tools/sync.cpp` 共 3028 行）上确认：

- `usage()` 在 `:49`，到 `:75` 结束。`restore` 两行在 `:66-:67`：`  restore <配对码> [--data-dir <根>]\n` 与 `                             把该快照里的学习表原样复制回数据根\n`；`prune` 两行 `:68-:69` 已带 `--dry-run`，可照它的写法。
- `runRestore(const std::string &code, const std::string &dataDir, bool hasDataDir, std::ostream &out, std::ostream &err)` 在 `:1168-:1220`：先 `!isSixDigits(code)` → `usage(err)` 退 `kExitUsage`；`resolveRoot` 空 → `kExitFail`；`learning/backups/<code>` 不是目录 → `err` 写 `备份不存在: learning/backups/<code>\n` 退 `kExitFail`。三张表按固定顺序 `weights.tsv → learning/weights.tsv`、`userdict.txt → userdict.txt`、`typos.tsv → learning/typos.tsv` 组成 `tables[]` 数组；循环里源文件不存在就 `continue`（不计数），存在则 `create_directories(dst.parent_path())`、`copy_file(..., overwrite_existing)`，失败写 `恢复失败: <dst>` 退 `kExitFail`，成功 `++copied`。末行输出 `restored=learning/backups/<code> files=<copied>\n` 退 `kExitOk`。
- `selftest()` 现有 **36** 条断言（`harness.check` 共 36 处），末行 `total=36 pass=36 fail=0`。`runRestore` 现有 3 个自检调用点：`:2228`（断言 23，restore 还原三份表）、`:2250`（断言 24，restore 未知码退 1）、`:2290-:2291`（断言 25，restore 只还原快照里的文件）。断言 36 的块在 `:2600-:2628`，之后 `:2630` 是 `std::filesystem::remove_all(work, ec);`，`:2631-:2632` 打 `total=… pass=… fail=…`；新断言追加在 `remove_all` 之前。
- `main()` 的 `restore` 分派在 `:2904-:2938`：循环认 `--data-dir <根>` / `--data-dir=<根>`，其他 `-` 开头的参数（含 `--dry-run=1`）`usage(std::cerr)` 退 `kExitUsage`，第二个位置参数同样退 2；最后 `:2936` 是 `return runRestore(code, dataDir, haveDataDir, std::cout, std::cerr);`。
- 夹具写法可照断言 36（`:2600` 起）与断言 26（`:2309` 起）：`writeAll` 造目录文件，`snapshotRoot(root)` 取整棵树的路径+内容快照对比「没被改动」。
- b199 验收文档（`docs/verification/b199.md`）记录：`./build/huixin-sync --selftest` 末行 `total=36 pass=36 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 36 → 38，`check-cli-selftest.sh` 的整份计数仍是 36，`check-deb.sh` 仍是 39。
- 仓库惯例每个进 main 的 PR 第三位 +1（`0.3.65` → `0.3.66`）。

## 要做

1. `usage()`：把 `:66-:67` 两行改成（其余行与退出码行原样不动）：
   - `  restore <配对码> [--dry-run] [--data-dir <根>]\n`
   - `                             把该快照里的学习表原样复制回数据根；--dry-run 只预览不写盘\n`
2. `runRestore` 加 `bool dryRun` 形参，放在 `hasDataDir` 之后、`out` 之前：
   `int runRestore(const std::string &code, const std::string &dataDir, bool hasDataDir, bool dryRun, std::ostream &out, std::ostream &err)`。
   - 参数校验、`resolveRoot`、备份不存在错误路径、`tables[]` 顺序、输出文案与退出码完全照旧。
   - 循环里源文件不存在照旧跳过；存在时 `dryRun == true` 只 `++copied`，**不调 `create_directories`、不调 `copy_file`、不写任何文件、不建任何目录**；`dryRun == false` 原样复制并走 `恢复失败` 错误路径。
   - 两种模式都输出 `restored=learning/backups/<code> files=<copied>\n` 并返回 `kExitOk`。
3. `main()` 的 `restore` 分派（`:2904-:2938`）：加 `bool dryRun = false;`，循环里在 `--data-dir` 分支之前认 `arg == "--dry-run"` 置真（任意位置、重复出现照常接受）；`--data-dir` 及其校验照旧；其他任何 `-` 开头的参数（含 `--dry-run=1`）仍 `usage(std::cerr)` 退 `kExitUsage`。最后调用 `runRestore(code, dataDir, haveDataDir, dryRun, std::cout, std::cerr)`。别的子命令分派一律不动。
4. `selftest()`：
   - 现有 3 个 `runRestore` 调用点（`:2228`、`:2250`、`:2290-:2291`）各补一个 `false` 形参，断言名与期望文本一字不改。
   - 在断言 36 的块之后、`:2630` `std::filesystem::remove_all(work, ec);` 之前追加 2 条断言（总数 36 → 38，末行应为 `total=38 pass=38 fail=0`）：
     - 第 37 条 `restore dry-run 只预览不写盘`：新根 `restoreDryRoot = work + "/restore-dry-root"`；快照 `learning/backups/123456/` 下写 `weights.tsv`（内容 `# snapshot weights\n`）与 `userdict.txt`（内容 `snapshot-userdict\n`），**不写 `typos.tsv`**（验「只统计存在的表」，份数应为 2）；数据根现有 `learning/weights.tsv`（`# current weights\n`）、`userdict.txt`（`current-userdict\n`）、`learning/typos.tsv`（`current-typos\n`）。先取 `before = snapshotRoot(restoreDryRoot)`，调 `runRestore("123456", restoreDryRoot, true, true, out, err)`，再取 `after`；断言 `rc == kExitOk`、`err` 为空、`out == "restored=learning/backups/123456 files=2\n"`、`before == after`（目录与文件一个字节没动）。断言名 `restore dry-run 只预览不写盘`，detail 贴 rc/out/err/same。
     - 第 38 条 `restore dry-run 结果与真还原一致`：接着同一个 `restoreDryRoot`，调 `runRestore("123456", restoreDryRoot, true, false, realOut, realErr)`；断言 `rc == kExitOk`、`realErr` 为空、`realOut.str() == "restored=learning/backups/123456 files=2\n"`、`readAll(restoreDryRoot + "/learning/weights.tsv") == "# snapshot weights\n"`、`readAll(restoreDryRoot + "/userdict.txt") == "snapshot-userdict\n"`、`readAll(restoreDryRoot + "/learning/typos.tsv") == "current-typos\n"`（快照里没有的表保持原样）。断言名 `restore dry-run 结果与真还原一致`，detail 贴 rc/realOut/realErr 与三份表比对结果。
   - 不改已有断言的期望文本，不改 `Harness`。
5. `VERSION` 写 `0.3.66`。
6. 新建 `docs/verification/b200.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b200.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=38 pass=38 fail=0`）；
   - `./build/huixin-sync --help` 完整输出（含新的 `restore <配对码> [--dry-run]` 两行）；
   - 真 CLI 演示（`/tmp` 下造根）：造根 `<根>/learning/backups/123456/` 放 `weights.tsv` 与 `userdict.txt`（不造 `typos.tsv`），根现有 `learning/weights.tsv`/`userdict.txt`/`learning/typos.tsv` 各写一行旧内容 → `restore 123456 --dry-run --data-dir <根>` 贴 `restored=learning/backups/123456 files=2` 与退出码 0，紧接 `cat` 三份表现有内容证明一份没被改；再跑 `restore 123456 --data-dir <根>` 贴同一行与退出码 0，`cat` 证明前两份换成快照内容、`typos.tsv` 保持旧内容；另测 `restore 999999 --data-dir <根>` 贴退出码 1、stderr 原文 `备份不存在: learning/backups/999999`、stdout 0 字节，`restore 123 --data-dir <根>` 贴退出码 2、stdout 0 字节，`restore 123456 --dry-run=1 --data-dir <根>` 贴退出码 2、stdout 0 字节；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.66_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.66_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=38 pass=38 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
7. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.66`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b200.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改不带 `--dry-run` 时 `restore` 的任何输出字节与退出码；不改其他子命令（`pull` / `unbundle` / `diff` / `pack` / `bundle` / `backups` / `prune` / `status` / `code`）的输出格式、参数与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现 `/home/<用户>/.` 这类家目录点目录绝对路径。

## 交付物

- `tools/sync.cpp` 的 `restore --dry-run` 实现与 2 条新 selftest 断言（总数 38）；`VERSION` 0.3.66。
- `docs/verification/b200.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 上面第 6 条列的全部原始输出；
  - `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 6 次。前 10 分钟先建 `docs/verification/b200.md` 骨架，第 8 次 Bash 之前必须改过 `tools/sync.cpp`。

**第 10 分钟前先建 `docs/verification/b200.md` 骨架**（节标题 + 口径写满），
再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
