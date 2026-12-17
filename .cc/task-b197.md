# 任务：huixin-sync status——只读汇总权重条数、抑制条数与快照（task-b197，Closes #965）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b194–b196 给 `huixin-sync` 补齐了快照备份、列出/回滚与清理（`backups` / `restore` / `prune`）。多设备运维还缺一个一眼看清数据根现状的入口：想知道本机学了多少条正向权重、有多少条抑制、留了几份快照、最新那份是哪个配对码，只能自己去翻 `learning/weights.tsv` 和 `learning/backups/`。本单加一个只读子命令 `status`。

## 已核实事实

均在 `origin/main 2e27f2c`（`VERSION=0.3.62`，`tools/sync.cpp` 共 2727 行）上确认：

- `usage()` 在 `:49`，到 `:72` 结束；现有子命令行：`backups` 两行 `:64-:65`、`restore` 两行 `:66-:67`、`prune` 两行 `:68-:69`；`--data-dir` 行 `:70`、退出码行 `:71`。
- 退出码常量 `kExitOk/kExitFail/kExitUsage/kExitMismatch` 在 `:36-:39`；`isSixDigits(std::string_view)` 在 `:287`；`resolveRoot(dataDir, hasDataDir, err)` 在 `:320`，根为空时把 `找不到数据目录：给 --data-dir` 写进 `err` 并返回空串。
- `loadLocalWeightTables(root, entries, suppressions)` 在 `:907`，到 `:970` 结束；只读、文件缺失按空表算、不建目录。`entries` / `suppressions` 是 `std::map<std::string, LocalWeightRow>`，`size()` 即正向/抑制条数。权重表里的抑制行靠 `source` 列等于 `huixin::GlobalLearner::kSuppressSource`（`src/core/global_learner.h:245`，值为 `suppress`）区分；载入时权重低于 `GlobalLearner::kSuppressFloor`（0.01）的抑制行直接丢弃，不做时间衰减。
- `runPrune(keep, dataDir, hasDataDir, out, err)` 在 `:1223`，到 `:1291` 结束；内部扫 `<root>/learning/backups` 直接子条目，`is_directory` 且 `isSixDigits(name)` 才算快照，修改时间读失败按 `file_time_type::min()`，排序规则「修改时间降序、同时间配对码升序」。`status` 的快照统计与「最新」直接照这套口径写。
- `// ---- 自检 ----` 在 `:1293`；`struct Harness` 在 `:1295`；`selftest()` 在 `:1366`，现有 **29** 条断言（`harness.check` 共 29 处，本机 `./build/huixin-sync --selftest` 末行 `total=29 pass=29 fail=0`）；`remove_all(work, ec)` 在 `:2358`，汇总行在 `:2359-:2361`。
- `main()` 在 `:2366`；`prune` 分派在 `:2666-:2724`（`:2723` 是 `return runPrune(...)`），末尾 `usage(std::cerr); return kExitUsage;` 在 `:2725-:2726`，函数收尾 `}` 在 `:2727`。
- 夹具写法可照 `:2245` 起第 26 条（prune 保留最新三份）与 `:1384` 起的 `fixtureBody`：`writeAll(path, content)`、`snapshotRoot(root)`、`dataRoot` 汇入 `work` 临时目录，时间用固定基准 `file_time_type(...)` + 小时偏移，不读 `now()`。
- b196 验收文档（`docs/verification/b196.md`）记录：`./build/huixin-sync --selftest` 末行 `total=29 pass=29 fail=0`，`scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- CI `version-bump` 只对 `src/`、`data/`、`assets/icons/png/`、`CMakeLists.txt` 强制 VERSION 变化；`tools/` 不必，但仓库惯例每个进 main 的 PR 第三位 +1（`0.3.62` → `0.3.63`）。
- CI `lint` 的 docs 路径脱敏只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`；验收文档里临时路径写 `/tmp/...` 或脱敏成 `~/...`。

## 要做

1. `usage()`：在 `prune` 两行之后、`--data-dir <目录>` 行之前插入两行（缩进与现有风格一致）：
   - `  status [--data-dir <根>]\n`
   - `                             只读汇总权重条数、抑制条数与快照数（不写盘）\n`
   其余行与退出码行原样不动。
2. 新增 `int runStatus(const std::string &dataDir, bool hasDataDir, std::ostream &out, std::ostream &err)`，放在 `runPrune` 之后、`// ---- 自检 ----` 之前：
   - 先 `resolveRoot`，根为空退 `kExitFail`（1）。
   - `LocalWeightTable entries; LocalWeightTable suppressions; loadLocalWeightTables(root, entries, suppressions);`，计数取 `entries.size()` 与 `suppressions.size()`。
   - 快照：`backupsDir = <root>/learning/backups`。用 `std::error_code` 版本 API（不抛异常）：目录不存在或 `ec` 非空 → 快照数 0、`latest` 为 `-`，**不建目录**；否则扫直接子条目，`is_directory` 为真且 `isSixDigits(name)` 的收集为 `(配对码, last_write_time)`，时间读失败按 `std::filesystem::file_time_type::min()`；按「修改时间降序、相同时间按配对码升序」排序；快照数 = 收集到的个数，`latest` = 排序后第 0 个的配对码（空列表为 `-`）。普通文件与名字非 6 位数字的目录跳过、不计数。
   - 固定四行输出，顺序不可换：
     - `out << "weights=" << entries.size() << '\n'`
     - `out << "suppressions=" << suppressions.size() << '\n'`
     - `out << "backups=" << 快照数 << '\n'`
     - `out << "latest=" << latest << '\n'`
   - 只读：不创建任何目录或文件、不改任何字节；成功退 `kExitOk`（0）。
3. `main()` 加 `status` 分派（放在 `prune` 分派之后、末尾 `usage(std::cerr)` 之前），照 `backups` 分派的写法：
   - 只认 `--data-dir <根>` / `--data-dir=<根>`（缺值 → `usage(std::cerr)` 退 2）；任何其他参数（含多余位置参数）→ `usage(std::cerr)` 退 2。
   - 调 `runStatus(dataDir, haveDataDir, std::cout, std::cerr)`。
4. `selftest()` 在现有第 29 条之后追加 3 条断言（总数 29 → 32，末尾 `total=32 pass=32 fail=0`），断言名与期望照写：
   - 第 30 条 `status 空根计数为零`：新根 `statusEmptyRoot`（`work + "/status-empty-root"`，不预建目录），调 `runStatus(statusEmptyRoot, true, out, err)`；断言 `rc == kExitOk`、`err` 为空、`out == "weights=0\nsuppressions=0\nbackups=0\nlatest=-\n"`、`exists(statusEmptyRoot + "/learning")` 为假。`harness.check("status 空根计数为零", ok, detail)`。
   - 第 31 条 `status 权重与快照计数`：新根 `statusRoot`（`work + "/status-root"`），用 `writeAll` 写 `statusRoot + "/learning/weights.tsv"`，内容为 `# huixin-weights v1` 头行加三行（制表符分隔）：
     - `nihao\t你好\t0.3000\t3\t2\t2026-01-01T00:00:00\t2026-01-02T00:00:00\tselect\t0`
     - `shijie\t世界\t0.2000\t2\t1\t2026-01-01T00:00:00\t2026-01-02T00:00:00\tselect\t0`
     - `nihao\t你号\t0.0500\t1\t1\t2026-01-01T00:00:00\t2026-01-02T00:00:00\tsuppress\t0`
     再在 `statusRoot + "/learning/backups"` 下用 `writeAll` 造三个合法快照目录，每个放一份 `weights.tsv`，修改时间用固定基准 `base`（同第 26 条的写法）设成：`111111` = base + 0h、`222222` = base + 2h、`333333` = base + 1h（刻意与字典序不同，验「按修改时间取最新」）；另放一个普通文件 `notes.txt` 与一个 3 位数字名目录 `123`。先取 `before = snapshotRoot(statusRoot)` 再调 `runStatus(statusRoot, true, out, err)`，跑完再取 `after`；断言 `rc == kExitOk`、`err` 为空、`out == "weights=2\nsuppressions=1\nbackups=3\nlatest=222222\n"`、`before == after`。
   - 第 32 条 `status 根为空退 1`：调 `runStatus("", true, out, err)`；断言 `rc == kExitFail`、`out` 为空、`err == "找不到数据目录：给 --data-dir\n"`。
   - 断言名字、失败 detail 按上面中文名写全，detail 里贴 rc/out/err。
5. `VERSION` 写 `0.3.63`。
6. 新建 `docs/verification/b197.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b197.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=32 pass=32 fail=0`）；
   - `./build/huixin-sync --help` 前 26 行（含 `status` 两行）；
   - 真 CLI 演示（`/tmp` 下造根）：空根 `status --data-dir <空根>` 贴四行原文与退出码 0，并 `ls -a <空根>` 证明没有建出 `learning`；造根 `<根>/learning/weights.tsv`（同上三行，用 `printf` 写制表符）与 `<根>/learning/backups/{111111,222222,333333}`（各放一份 `weights.tsv`，`touch -d` 给 `222222` 最新、`111111` 最旧），再放 `notes.txt` 与 `123/`，`status --data-dir <根>` 贴四行原文与退出码 0；`status --data-dir <根> bogus` 与 `status --data-dir` 各贴退出码 2、stdout 0 字节；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.63_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.63_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=32 pass=32 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
7. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.63`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b197.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改 `pull` / `unbundle` / `diff` / `pack` / `bundle` / `backups` / `restore` / `prune` 的既有输出格式与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现 `/home/<用户>/.` 这类家目录点目录绝对路径。

## 交付物

- `tools/sync.cpp` 的 `status` 实现与 3 条新 selftest 断言；`VERSION` 0.3.63。
- `docs/verification/b197.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 上面第 6 条列的全部原始输出；
  - `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 45 轮，构建最多 6 次。前 10 分钟先建 `docs/verification/b197.md` 骨架，第 8 次 Bash 之前必须改过 `tools/sync.cpp`。

**第 10 分钟前先建 `docs/verification/b197.md` 骨架**（节标题 + 口径写满），
再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
