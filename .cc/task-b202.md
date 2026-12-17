# 任务：huixin-sync prune --json——单行 JSON 列出保留数、保留码与被删码（task-b202，Closes #980）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`status` 与 `backups` 已有 `--json` 单行输出，脚本可直接解析；`prune` 仍只打逐行 `removed=<码>` 加末行 `kept=N removed=M`。要拿「这次删了哪几份、还留几份」只能自己数行、切行。本单给 `prune` 加 `--json`，并允许与 `--dry-run` 同用（预演时也拿到同一份 JSON）；不带开关时输出逐字节不变。

## 已核实事实

均在 `origin/main 6118586`（`VERSION=0.3.67`，`tools/sync.cpp` 共 3155 行）上确认：

- `usage()` 的 prune 两行在 `:68-:69`：`  prune [--keep <N>] [--dry-run] [--data-dir <根>]\n` 与 `                             按快照修改时间只留最近 N 份快照（默认 3），其余删除；--dry-run 只预览不删\n`。
- `runPrune(int keep, const std::string &dataDir, bool hasDataDir, bool dryRun, std::ostream &out, std::ostream &err)` 在 `:1245-1246`，函数体到 `:1317`（`:1318` 起是 `runStatus`）。
  - `keep <= 0` → `usage(err)` 退 `kExitUsage`；`resolveRoot` 空 → `kExitFail`。
  - `learning/backups` 缺失或不是目录 → `:1259` `out << "kept=0 removed=0\n"; return kExitOk;`（此时不建目录）。
  - 只收 6 位数字目录（`isSixDigits`），按 `last_write_time` 降序、同时间按码升序排；`keepCount`（`:1292`）= min(快照数, keep)；第 `keepCount` 之后逐个 `remove_all`（`dryRun` 为真时只收集不删），失败打 `删除失败: learning/backups/<码>` 退 `kExitFail`。
  - 被删码在 `:1309` 排序后逐行 `out << "removed=" << code << '\n'`（`:1311`），末行 `:1313` `out << "kept=" << keepCount << " removed=" << removed.size() << '\n';`。
- `main()` 的 `prune` 分派在 `:3065-3125`：`int keep = 3;`、`bool dryRun = false;`，循环认 `--dry-run`、`--keep <N>`、`--keep=<N>`、`--data-dir <根>`、`--data-dir=<根>`；其他任何参数（含 `--json`、`--json=1`）走 `else` → `usage(std::cerr)` 退 `kExitUsage`。`:3124-3125` 是 `return runPrune(keep, dataDir, haveDataDir, dryRun, std::cout, std::cerr);`。
- 现有 `runPrune` 调用点 7 处：`:2358`（断言 26，保留最新三份）、`:2386`（断言 27，跳过非快照条目）、`:2410`（断言 28，空根无目录）、`:2428`、`:2431`（断言 29，`keep` 非正退 2）、`:2609`（dry-run 预览）、`:2627`（dry-run 后真删），`:3124` 是 main 分派。
- `selftest()` 现有 **40** 条断言（`harness.check` 共 40 处），末行 `total=40 pass=40 fail=0`；最后一条（断言 40）块之后是 `:2750` `std::filesystem::remove_all(work, ec);`，`:2751-2753` 打 `total=… pass=… fail=…`。新断言追加在 `remove_all` 之前。
- 断言 26/27 用 `std::filesystem::last_write_time(dir, base + std::chrono::hours(i))` 造递增 mtime（`base` 取 `100000` 小时）；新断言照这个写法造夹具，别依赖真实时钟。
- `docs/verification/b201.md` 记录：`./build/huixin-sync --selftest` 末行 `total=40 pass=40 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 40 → 42，`check-cli-selftest.sh` 的整份计数仍是 36，`check-deb.sh` 仍是 39。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，第三位 +1）。

## 要做

1. `usage()`：把 `:68` 改成 `  prune [--json] [--keep <N>] [--dry-run] [--data-dir <根>]\n`，`:69` 描述行末尾补 `；--json 输出单行 JSON`，其余行与退出码行原样不动。
2. `runPrune` 加 `bool json` 形参，放在 `dryRun` 之后、`out` 之前：
   `int runPrune(int keep, const std::string &dataDir, bool hasDataDir, bool dryRun, bool json, std::ostream &out, std::ostream &err)`。
   - `json == false`：输出与退出码与现在逐字节相同（空根 `kept=0 removed=0\n`；否则逐行 `removed=<码>` + 末行 `kept=<k> removed=<m>\n`）。
   - `json == true`：只在最后打一行 `{"keep":<keep>,"kept":<keepCount>,"removed":["<码1>",...]}` 加 `\n`，其中 `removed` 按码升序（沿用已有的 `std::sort(removed…)`）。`learning/backups` 缺失或不是目录时打 `{"keep":<keep>,"kept":0,"removed":[]}` 后返回 `kExitOk`，仍然不建目录。`--dry-run` 与 `--json` 同用时打同一份 JSON，但不删任何目录。删除失败仍写 `err` 并返回 `kExitFail`（json 模式下失败前不输出半截 JSON：先收集、成功后再打）。
   - 扫描口径、排序、`keep <= 0` 与 `resolveRoot` 失败分支不变。
3. `main()` 的 `prune` 分派（`:3065-3125`）：加 `bool json = false;`，循环里认 `arg == "--json"` 置真（任意位置、重复出现照常接受）；其余分支与校验照旧；其他任何参数（含 `--json=1`）仍 `usage(std::cerr)` 退 `kExitUsage`。最后调用 `runPrune(keep, dataDir, haveDataDir, dryRun, json, std::cout, std::cerr)`。别的子命令分派一律不动。
4. `selftest()`：
   - 现有 7 个 `runPrune` 调用点（`:2358`、`:2386`、`:2410`、`:2428`、`:2431`、`:2609`、`:2627`）在 `dryRun` 实参之后各补一个 `false`，断言名与期望文本一字不改。
   - 在断言 40 的块之后、`:2750` `std::filesystem::remove_all(work, ec);` 之前追加 2 条断言（总数 40 → 42，末行应为 `total=42 pass=42 fail=0`）：
     - 第 41 条 `prune json 空根计数为零`：新根 `pruneJsonEmptyRoot = work + "/prune-json-empty-root"`（不建 `learning/backups`）；调 `runPrune(3, pruneJsonEmptyRoot, true, false, true, out, err)`；断言 `rc == kExitOk`、`err` 为空、`out == "{\"keep\":3,\"kept\":0,\"removed\":[]}\n"`、`learning/backups` 仍不存在。detail 贴 rc/out/err。
     - 第 42 条 `prune json 列出删除项`：新根 `pruneJsonRoot = work + "/prune-json-root"`，`learning/backups/` 下建 `111111`、`222222`、`333333`、`444444` 四个目录（各写一份 `weights.tsv`），mtime 依次为 base+0h/1h/2h/3h；再写文件 `notes.txt` 与非 6 位目录 `123`。先干跑：`runPrune(2, pruneJsonRoot, true, true, true, out, err)`，断言 `rc == kExitOk`、`err` 为空、`out == "{\"keep\":2,\"kept\":2,\"removed\":[\"111111\",\"222222\"]}\n"`，四个快照目录全在。再真删：`runPrune(2, pruneJsonRoot, true, false, true, realOut, realErr)`，断言同一行 JSON、`111111`/`222222` 已不存在、`333333`/`444444`/`123` 与 `notes.txt` 仍在。断言名 `prune json 列出删除项`，detail 贴 rc/out/err。整个块只建自己的根，不改已有断言的期望文本，不改 `Harness`。
5. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（本轮为 `0.3.68`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b202.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改不带 `--json` 时 `prune` 的任何输出字节与退出码；不改其他子命令（`pull` / `unbundle` / `diff` / `pack` / `bundle` / `restore` / `backups` / `status` / `code`）的输出格式、参数与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现家目录点目录绝对路径。

## 交付物

1. `tools/sync.cpp`：`usage()` 两行、`runPrune` 的 `json` 分支、`main()` 的 `prune` 分派、7 个既有调用点补参、2 条新断言。
2. `VERSION` 第三位 +1（`0.3.68`）。
3. 新建 `docs/verification/b202.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b202.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=42 pass=42 fail=0`）；
   - `./build/huixin-sync --help` 完整输出（含新的 `prune [--json]` 两行）；
   - 真 CLI 演示（`mktemp -d` 造根，五个快照码 + 非 6 位目录 + 文件）：`prune --data-dir <根>` 贴逐行 `removed=` 与末行 `kept=…`、退出码 0；`prune --keep 2 --json --data-dir <根>` 贴 `{"keep":2,"kept":2,"removed":[...]}` 与退出码 0；`prune --keep 2 --dry-run --json --data-dir <根>` 贴同一行 JSON 且目录数未变；空根 `prune --json --data-dir <空根>` 贴 `{"keep":3,"kept":0,"removed":[]}` 与退出码 0；`prune --json=1 --data-dir <根>` 贴退出码 2、stdout 0 字节；`prune --json --json --keep 1 --data-dir <根>`（重复开关）贴退出码 0 与同一行 JSON；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.68_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.68_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=42 pass=42 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
4. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.68`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 3 次。第 20 轮前 `tools/sync.cpp` 的四处改动与 2 条新断言必须全部落地。

**第 10 分钟前先建 `docs/verification/b202.md` 骨架**（节标题 + 口径写满），再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。