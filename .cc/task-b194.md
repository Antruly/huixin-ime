# 任务：huixin-sync pull/unbundle --backup——导入前留一份学习表快照（task-b194，Closes #956）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

多设备同步时，`huixin-sync pull` / `unbundle` 会直接改本机学习表（`learning/weights.tsv`、`userdict.txt`、`learning/typos.tsv`），合错了没法回退。本单给这两个导入子命令加一个可选的纯附加开关 `--backup`：不加时行为与输出逐字节不变；加了先在写入前把已有表原样复制到 `<数据根>/learning/backups/<配对码>/`，再照常导入。

## 已核实事实

均在 `origin/main 42521b2`（`VERSION=0.3.59`，`./build/huixin-sync --version` 输出 `huixin-sync 0.3.59`）上确认：

- `tools/sync.cpp` 共 1941 行。`usage()` 在 `:46`，`pull` 行在 `:56`（`"  pull <导出文件> --code <6位> [--data-dir <根>]\n"`），`unbundle` 行在 `:58`（`"  unbundle <导出文件> --code <6位> [--data-dir <根>]\n"`），说明行在 `:57`、`:59`，退出码行在 `:62`。
- `runPull(file, code, dataDir, hasDataDir, out, err)` 在 `:337`，到 `:384` 结束。流程：校验 `code` 六位 → `loadExport` → `digestOf` 比配对码 → `resolveRoot` → `importWeights`（`:323`，内部走 `GlobalLearner::load(body)`）→ 打印 `added=… merged=… bad=…\n`。
- `runUnbundle(file, code, dataDir, hasDataDir, out, err)` 在 `:698`，到 `:748` 结束。流程同上，配对码通过后 `parseBundleBody` → `importWeights` → `appendUniqueLines` 写 `userdict.txt` 与 `learning/typos.tsv` → 打印 `weights_added=… weights_merged=… weights_bad=… userdict_added=… typos_added=…\n`。
- `main()` 的 `pull` 分派在 `:1728-1772`，`unbundle` 分派在 `:1842-1887`；参数解析逐条照抄（`--code` / `--data-dir` 的空格与等号两种写法、缺值退 2、未知 `-` 开头退 2、多个位置参数退 2）。`diff` 的 `--list` 开关在 `:1889-1937`，可直接照它的写法加 `bool backup = false;` 与 `else if (arg == "--backup") { backup = true; }`。
- 三份学习表相对数据根的路径：`learning/weights.tsv`、`userdict.txt`（在根目录，不在 `learning/` 下）、`learning/typos.tsv`。`runBundle`（`:535` 起）里就是这么拼的，`:545-552`。
- `writeAll`（`:1107`）会 `create_directories` 再覆盖写；`readAll`（`:1095`）按二进制读整份，文件不存在返回空串。`snapshotRoot` 在 `:1121`，递归记录根下所有常规文件的相对路径与内容。
- `selftest()` 在 `:1144`，现有 17 条断言（`harness.check` 计数 17，本机 `./build/huixin-sync --selftest` 末行 `total=17 pass=17 fail=0`）；夹具：`exportFile` 两条权重 + `broken-line`，`pairingCode` 取 code 输出第 5 位起 6 位；`bundleFile` / `bundleCode` 由第 8 条生成；`dataRoot` 在 bundle 夹具里被写入 `userdict.txt`（`# 注释\n会心\tthuixin\n`）与 `learning/typos.tsv`（`\nhuixn\t会心\n`）；`unbundleRoot` 经第 9 条后已有三份表。
- 现有 `runPull` 调用点 4 处（`:1223`、`:1238`、`:1260`、`:1297`），`runUnbundle` 调用点 5 处（`:1386`、`:1418`、`:1444`，另在断言外有若干，按 `grep -n runUnbundle tools/sync.cpp` 全改）。
- 本机实测：`bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`tools/sync.cpp` 无 `#include <chrono>`，本单不需要时间戳。
- CI `version-bump` 只对 `src/`、`data/`、`assets/icons/png/`、`CMakeLists.txt` 强制 VERSION 变化；`tools/` 不必，但本仓库惯例每个进 main 的 PR 仍把第三位 +1（`0.3.59` → `0.3.60`）。
- CI `lint` 的 docs 路径脱敏只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`；验收文档里临时路径写 `/tmp/...` 或脱敏成 `~/...`。

## 要做

1. `usage()`：`pull` 与 `unbundle` 行尾各加 `[--backup]`，即
   `  pull <导出文件> --code <6位> [--data-dir <根>] [--backup]` 与
   `  unbundle <导出文件> --code <6位> [--data-dir <根>] [--backup]`；
   两行说明分别改为 `验配对码后把权重合并进数据根；--backup 导入前先备份已有学习表` 与 `验配对码后合并权重并追加用户词库与敲错表；--backup 导入前先备份已有学习表`；退出码行不动。
2. `main()` 的 `pull` 与 `unbundle` 分派各加 `bool backup = false;`，在 `--data-dir=` 分支之后、未知开关判定之前加 `else if (arg == "--backup") { backup = true; }`，并把 `backup` 传给 `runPull` / `runUnbundle`（签名加一个 `bool backup` 参数，放在 `hasDataDir` 之后；更新全部调用点，selftest 里已有调用传 `false`）。
3. 写一个内部辅助 `backupLearningTables(root, code, err)`（放在 `importWeights` 附近）：
   - 目标目录定死 `<root>/learning/backups/<code>`（`code` 即已验过的 6 位配对码），先 `create_directories`（已存在则沿用，同名文件覆盖）。
   - 只处理三对源→目标：`<root>/learning/weights.tsv` → `…/learning/backups/<code>/weights.tsv`、`<root>/userdict.txt` → `…/userdict.txt`、`<root>/learning/typos.tsv` → `…/typos.tsv`。源文件存在才复制，按二进制原样复制（逐字节相同，不追加换行、不改编码）；源不存在就跳过、不造空文件。
   - 三份源都不存在时仍建出 `<root>/learning/backups/<code>` 目录（可以为空），这样输出与路径稳定。
   - 备份目录建失败或任一复制写失败：返回 `kExitFail`，`err` 写 `备份失败: <路径>\n`，**不得**再往下改学习表。
4. `runPull` / `runUnbundle`：
   - 位置固定在配对码校验通过、`resolveRoot` 成功、`loadExport` 成功之后，`importWeights` 之前；`backup` 为真时先调 `backupLearningTables(root, code, err)`，失败直接返回 `kExitFail`（此时学习表零改动）。
   - 成功时输出：原有那行汇总逐字节不变，`backup` 为真时在汇总行之后再打一行 `backup=learning/backups/<code>\n`（相对路径，固定正斜杠）。`backup` 为假时不打这行，也不建任何目录/文件。
   - 错码、用法错误、读导出文件失败这些更早的路径完全不碰备份逻辑。
5. `selftest()` 追加 4 条断言（沿用现有 `Harness` 与 `snapshotRoot` 写法，编号接在第 17 条后，发布在文件末尾 `total=` 之前）：
   - 第 18 条 `pull --backup 备份原内容`：对已有 `dataRoot` 记下 `learning/weights.tsv` 的旧字节（`oldWeights`），用一个新的 `pullBackupFile`（可另 `pack` 一个夹具导出，或复用能导入新行的导出文件）与正确配对码调 `runPull(..., true, ...)`；断言 `rc==kExitOk`、`out` 第一行以 `added=` 开头、第二行恰为 `backup=learning/backups/<code>\n`（即 `out` 有两行）、`<dataRoot>/learning/backups/<code>/weights.tsv` 内容逐字节等于 `oldWeights`、且 `userdict.txt`/`typos.tsv` 的备份分别等于 `dataRoot` 现有这两份的内容；再跑一次不带 `--backup` 的 `runPull(..., false, ...)` 断言输出只有一行汇总、没有新增其他文件。
   - 第 19 条 `unbundle --backup 备份三份表`：在已导入过的 `unbundleRoot` 或新根先用 `runUnbundle(..., false, ...)` 造出三份表并记下字节，再调 `runUnbundle(..., true, ...)`；断言 `out` 第二行 `backup=learning/backups/<code>\n`、备份目录下 `weights.tsv`/`userdict.txt`/`typos.tsv` 三份都与调用前逐字节相同。
   - 第 20 条 `不加 --backup 无 backups 目录`：在干净根 `noBackupRoot` 上 `runPull(..., false, ...)` 与 `runUnbundle(..., false, ...)`（或用先前的 `diffRoot` 类空根），断言 `rc==kExitOk`、`std::filesystem::exists(noBackupRoot + "/learning/backups")` 为假、`out` 行数与现有断言一致（无 `backup=` 行）。
   - 第 21 条 `错码 --backup 零写入`：对已有 `dataRoot` 做 `snapshotRoot`，用错码调 `runPull(..., true, ...)` 与 `runUnbundle(..., true, ...)`，断言两次都 `rc==kExitMismatch`、`out` 为空、`snapshotRoot` 前后相同（备份目录也没被建出：`exists(dataRoot + "/learning/backups/" + wrongCode)` 为假）。
   - 新断言的名字、失败时的 detail 都按上面中文名写全，detail 里贴 rc/out/err 便于判因。
6. `VERSION` 写 `0.3.60`。
7. 新建 `docs/verification/b194.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b194.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（末行 `total=<N> pass=<N> fail=0`，N ≥ 21，逐条列原样 PASS 行）；
   - `./build/huixin-sync --help` 前 16 行（含带 `[--backup]` 的两行）；
   - 真 CLI 演示：`/tmp` 下造数据根 `pack` 出导出文件、`pull --code … --backup` 贴两行原样输出并用 `sha256sum`/`cmp` 证明备份文件等于导入前文件；再对已有根 `unbundle --code … --backup` 证明三份表备份逐字节相同；不带 `--backup` 再跑一次贴单行输出并 `find <根> -type d -name backups` 证明没有备份目录；错码 `--backup` 贴退出码 3、stdout 0 字节、stderr 原文与 `find` 无备份目录；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.60_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.60_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
   - `git diff --check` 无输出。
8. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.60`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b194.md` 以外的文件（新断言若需夹具文件，一律在 `work` 临时目录里现场写）。
- 不加网络调用；不加时间戳/随机数，备份路径只由配对码决定；不改已有子命令的既有输出格式。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现 `/home/<用户>/.` 这类家目录点目录绝对路径。

## 交付物

- `tools/sync.cpp` 的 `--backup` 实现与 4 条新 selftest 断言；`VERSION` 0.3.60。
- `docs/verification/b194.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 上面第 7 条列的全部原始输出；
  - `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 45 轮，构建最多 6 次。前 10 分钟先建 `docs/verification/b194.md` 骨架，第 8 次 Bash 之前必须改过 `tools/sync.cpp`。

**第 10 分钟前先建 `docs/verification/b194.md` 骨架**（节标题 + 口径写满），
再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
