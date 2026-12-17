# 任务：huixin-sync prune——按快照时间只留最近 N 份，清掉旧备份（task-b196，Refs #962）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b194 给 `pull` / `unbundle` 加了 `--backup`，每次导入都在 `<数据根>/learning/backups/<配对码>/` 留一份快照；b195 补了 `backups` 列出与 `restore` 回滚。快照只增不减，没有上限。本单加一个清理子命令 `prune`：按目录修改时间只保留最近 N 份快照，其余删掉。

## 已核实事实

均在 `origin/main a3ee645`（`VERSION=0.3.61`，`./build/huixin-sync --version` 输出 `huixin-sync 0.3.61`）上确认：

- `tools/sync.cpp` 共 2480 行。`usage()` 在 `:48`，到 `:69` 结束；`backups` 两行在 `:63-:64`，`restore` 两行在 `:65-:66`，`--data-dir <目录>` 行 `:67`，退出码行 `:68`。
- 退出码常量 `kExitOk/kExitFail/kExitUsage/kExitMismatch` 在 `:35-:38`；`isSixDigits(std::string_view)` 在 `:284`；`resolveRoot(dataDir, hasDataDir, err)` 在 `:317`，根为空时已把错写进 `err` 并返回空串。
- `runBackups(dataDir, hasDataDir, out, err)` 在 `:1131`，到 `:1161` 结束；`runRestore(code, dataDir, hasDataDir, out, err)` 在 `:1163`，到 `:1216` 结束，末尾 `out << "restored=learning/backups/" << code << " files=" << copied << '\n'`。
- `Harness` 在 `:1220` 起；`selftest()` 在 `:1291`，现有 **25** 条断言（`harness.check` 共 25 处，本机 `./build/huixin-sync --selftest` 末行 `total=25 pass=25 fail=0`），末尾汇总行在 `:2171`，收尾 `std::filesystem::remove_all(work, ec)` 在 `:2170`。
- `main()` 在 `:2178`；`backups` 分派在 `:2422-:2442`，`restore` 分派在 `:2444-:2477`，末尾 `usage(std::cerr); return kExitUsage;` 在 `:2478-:2479`，函数收尾 `}` 在 `:2480`。
- 现有 include（`:14-:31`，`<algorithm>` 到 `<vector>`）里**没有** `<chrono>`；本单要设/比目录修改时间，可在 `:17` 的 `<cstdlib>` 之前按字母序补 `#include <chrono>`。
- 本机实测：`bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- CI `version-bump` 只对 `src/`、`data/`、`assets/icons/png/`、`CMakeLists.txt` 强制 VERSION 变化；`tools/` 不必，但仓库惯例每个进 main 的 PR 第三位 +1（`0.3.61` → `0.3.62`）。
- CI `lint` 的 docs 路径脱敏只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`；验收文档里临时路径写 `/tmp/...` 或脱敏成 `~/...`。

## 要做

1. `usage()`：在 `restore` 两行之后、`--data-dir <目录>` 行之前插入两行（缩进与现有风格一致）：
   - `  prune [--keep <N>] [--data-dir <根>]\n`
   - `                             按快照修改时间只留最近 N 份快照（默认 3），其余删除\n`
   其余行与退出码行原样不动。
2. 新增 `int runPrune(int keep, const std::string &dataDir, bool hasDataDir, std::ostream &out, std::ostream &err)`，放在 `runRestore` 之后、`// ---- 自检 ----` 之前：
   - `keep <= 0` → `usage(err)` 退 `kExitUsage`（2），不碰文件系统。
   - 先 `resolveRoot`，根为空退 `kExitFail`（1）。
   - `backupsDir = <root>/learning/backups`。`std::filesystem::is_directory(backupsDir, ec)` 为假或 `ec` 非空（目录不存在）→ `out << "kept=0 removed=0\n"`，退 0，**不建目录**。
   - 收集 `backupsDir` 的直接子条目：`is_directory` 为真且 `isSixDigits(name)` 的进列表；普通文件、名字不是 6 位数字的目录一律跳过，不动、也不计入 `kept`。遍历全部用 `std::error_code` 版本 API，不抛异常。
   - 每个合法快照读 `std::filesystem::last_write_time(path, ec)`；读失败时把时间当最小的（排最后）。按「修改时间降序、相同时间按配对码升序」排序（`std::sort` + 明确的比较函数，保证确定性）。
   - 前 `keep` 个留下；其余按排序后的顺序逐个 `std::filesystem::remove_all(dir, ec)`：失败立刻 `err << "删除失败: learning/backups/" << code << '\n'` 并退 `kExitFail`（不再继续删后面的）。
   - 收集实际删掉的配对码，按字典序升序每行 `out << "removed=" << code << '\n'`；最后一行 `out << "kept=" << keptCount << " removed=" << removedCount << '\n'`（`keptCount` = 留下的合法快照数，`removedCount` = 实际删除数；一个都没删时只打最后这一行）。成功退 0。不删 `learning/backups` 目录本身。
3. `main()` 加 `prune` 分派（放在 `restore` 分派之后、末尾 `usage(std::cerr)` 之前），照 `backups` 分派的写法：
   - 只认 `--keep <N>` / `--keep=<N>`（缺值退 2）、`--data-dir <根>` / `--data-dir=<根>`（缺值退 2）；任何其他参数 → `usage(std::cerr)` 退 2。
   - `<N>` 必须非空、全为 ASCII 数字 `0-9`、数值 ≥ 1；`0`、负数、非数字（如 `abc`）→ `usage(std::cerr)` 退 2。`--keep` 缺省 3。
   - 调 `runPrune(keep, dataDir, haveDataDir, std::cout, std::cerr)`。
4. `selftest()` 在现有第 25 条之后追加 4 条断言（总数 25 → 29，末尾 `total=29 pass=29 fail=0`），夹具全在 `work` 临时目录里，复用 `writeAll` / `snapshotRoot` / `runPrune`：
   - 第 26 条 `prune 保留最新三份`：新根 `pruneRoot`，在其 `learning/backups/` 下用 `writeAll` 造五个合法快照目录 `111111`、`222222`、`333333`、`444444`、`555555`（每个目录里写一份 `weights.tsv`，内容带配对码便于认）；再用 `std::filesystem::last_write_time` 给五个目录分别设成递增的修改时间（用 `file_time_type::min() + std::chrono::hours(k)` 或等价的固定基准 + 偏移，**不要**用 `now()` 现读，保证可复现；写完文件后再设时间，设在目录本身）。调 `runPrune(3, pruneRoot, true, ...)`，断言 `rc == kExitOk`、`err` 为空、`out == "removed=111111\nremoved=222222\nkept=3 removed=2\n"`、剩下恰为 `333333`/`444444`/`555555` 三个目录（用 `snapshotRoot` 的 key 或 `exists` 逐个核）。
   - 第 27 条 `prune 跳过非快照条目`：在第 26 条留下的 `pruneRoot` 的 `learning/backups/` 里再放一个普通文件 `notes.txt` 和一个 3 位数字名目录 `123`，调 `runPrune(1, pruneRoot, true, ...)`；断言 `rc == kExitOk`、`err` 为空、`out == "removed=333333\nremoved=444444\nkept=1 removed=2\n"`、只剩 `555555`、`123` 目录与 `notes.txt` 文件都还在且 `notes.txt` 内容未变。
   - 第 28 条 `prune 空根无目录`：新根 `pruneEmptyRoot`，调 `runPrune(3, pruneEmptyRoot, true, ...)`；断言 `rc == kExitOk`、`err` 为空、`out == "kept=0 removed=0\n"`、`exists(pruneEmptyRoot + "/learning/backups")` 为假。
   - 第 29 条 `prune keep 非正退 2`：调 `runPrune(0, pruneRoot, true, ...)` 与 `runPrune(-1, pruneRoot, true, ...)`；断言两次都 `rc == kExitUsage`、`out` 为空、`err` 非空、`snapshotRoot(pruneRoot)` 前后完全相同（零改动）。
   - 断言名字、失败 detail 按上面中文名写全，detail 里贴 rc/out/err。
5. `VERSION` 写 `0.3.62`。
6. 新建 `docs/verification/b196.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b196.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=29 pass=29 fail=0`）；
   - `./build/huixin-sync --help` 前 24 行（含 `prune` 两行）；
   - 真 CLI 演示（`/tmp` 下造根 `<根>/learning/backups/{111111,222222,333333,444444}`，各放一份 `weights.tsv`，用 `touch -d` 给出递增修改时间）：`prune --keep 2 --data-dir <根>` 贴退出码与 stdout 原文（`removed=111111`、`removed=222222`、`kept=2 removed=2`）；`ls` 证明只剩 `333333`/`444444`；再放一个普通文件与一个 `123` 目录，`prune --keep 1 --data-dir <根>` 后贴输出与 `ls`（两者仍在）；空根 `prune --data-dir <空根>` 贴 `kept=0 removed=0` 与退出码 0 并证明目录未创建；`prune --keep 0 --data-dir <根>` 与 `prune --keep abc --data-dir <根>` 各贴退出码 2、stdout 0 字节；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.62_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.62_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=29 pass=29 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
7. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.62`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b196.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改 `pull` / `unbundle` / `diff` / `pack` / `bundle` / `backups` / `restore` 的既有输出格式与退出码；不改 `--backup` 的备份目录结构与命名；不加网络调用；输出里不打当前时间/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现 `/home/<用户>/.` 这类家目录点目录绝对路径。

## 交付物

- `tools/sync.cpp` 的 `prune` 子命令实现与 4 条新 selftest 断言；`VERSION` 0.3.62。
- `docs/verification/b196.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 上面第 6 条列的全部原始输出；
  - `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 45 轮，构建最多 6 次。前 10 分钟先建 `docs/verification/b196.md` 骨架，第 8 次 Bash 之前必须改过 `tools/sync.cpp`。

**第 10 分钟前先建 `docs/verification/b196.md` 骨架**（节标题 + 口径写满），
再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
