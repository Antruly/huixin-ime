# 任务：huixin-sync backups/restore——列出 --backup 快照并在导入合错时回滚学习表（task-b195，Closes #959）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

上一单 b194 给 `huixin-sync pull` / `unbundle` 加了 `--backup`：导入前把三份学习表复制到 `<数据根>/learning/backups/<配对码>/`。快照落地后没有查看和回滚入口，合错了仍然要手工挪文件。本单加两个子命令：

- `backups [--data-dir <根>]`：列出现有快照的配对码，按字典序每行一个；
- `restore <配对码> [--data-dir <根>]`：把该快照里存在的三份表原样复制回数据根。

## 已核实事实

均在 `origin/main c9d457c`（`VERSION=0.3.60`，`tools/sync.cpp` 共 2176 行）上确认：

- `usage()` 在 `:47`，到 `:64` 结束。现有子命令行：`pull` `:56-57`、`unbundle` `:58-59`、`diff` `:60-61`；`--data-dir` 行 `:62`，退出码行 `:63`。
- `isSixDigits(std::string_view)` 在 `:279`；`resolveRoot(dataDir, hasDataDir, err)` 在 `:312`；`importWeights` 在 `:323`；
  `backupLearningTables(root, code, err)` 在 `:339`，到 `:377` 结束，内部三对源→目标在 `:349-353`：
  `learning/weights.tsv`、`userdict.txt`、`learning/typos.tsv`，备份目录为 `<root>/learning/backups/<code>`。
- `runPull(file, code, dataDir, hasDataDir, backup, out, err)` 在 `:379`，到 `:421` 结束；`runUnbundle(...)` 在 `:746`，到 `:804` 结束。
- `readAll(path)` 在 `:1149`（文件不存在返回空串，二进制整读）；`writeAll(path, content)` 在 `:1158`（自动 `create_directories(parent_path)` 再覆盖写）；`snapshotRoot(root)` 在 `:1175`，返回 `std::map<std::string,std::string>`（相对路径用 `generic_string()` → 正斜杠）。
- `selftest()` 在 `:1198`，`std::cout << "total=" ...` 在 `:1923`，现 21 条断言，本机 `./build/huixin-sync --selftest` 末行 `total=21 pass=21 fail=0`。
  已有夹具：`exportFile` / `badFile`、`bundleFile` / `bundleCode`（由第 8 条生成）、`dataRoot`、`unbundleRoot`、`pullBackupFile` / `pullBackupCode`（第 18 条起，b194 新增）；第 18–21 条已经覆盖 `--backup` 的备份内容与错码零写入。
- `main()` 在 `:1930`；分派顺序 `pull` `:1956`、`pack` `:2006`、`bundle` `:2040`、`unbundle` `:2074`、`diff` `:2124`，末尾 `usage(std::cerr); return kExitUsage;` 在 `:2174-2175`。
  `diff` 分派（`:2124` 起）只有 `--code` / `--data-dir`（空格与等号两种写法）/ `--list` 三种开关与一个位置参数，可照它的写法加只有 `--data-dir` 的 `backups` 与带一个位置参数 `code` 的 `restore`。
- `VERSION` 现为 `0.3.60`，本单抬到 `0.3.61`（`tools/` 改动 CI 不强制，但仓库惯例每个进 main 的 PR 第三位 +1）。
- 上一单实测：`bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- CI `lint` 的 docs 路径脱敏只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`；验收文档里临时路径写 `/tmp/...` 或脱敏成 `~/...`。

## 要做

1. `usage()`：在 `diff` 两行之后、`--data-dir` 行之前插入两段（说明行缩进与现有风格一致）：
   - `  backups [--data-dir <根>]\n` + `                             列出 learning/backups/ 下的快照配对码（字典序）\n`
   - `  restore <配对码> [--data-dir <根>]\n` + `                             把该快照里的学习表原样复制回数据根\n`
   其余行与退出码行原样不动。
2. 写两个运行函数（放在 `runDiff` 之后、`selftest` 之前的空闲位置，命名与现有 `runPull`/`runDiff` 一致）：
   - `int runBackups(const std::string &dataDir, bool hasDataDir, std::ostream &out, std::ostream &err)`：
     先 `resolveRoot`（根为空退 1）。扫 `<root>/learning/backups` 的直接子目录：目录不存在 → 不报错、不建目录、零输出、退 0；`is_directory` 为真且名字恰为 6 位数字（`isSixDigits`）的条目收进 `std::vector<std::string>`，`std::sort` 后每行一个码 `out << code << '\n'`；其它条目（普通文件、名字不是 6 位数字）跳过。全部成功退 0。用 `std::error_code` 版本 API，不抛异常。
   - `int runRestore(const std::string &code, const std::string &dataDir, bool hasDataDir, std::ostream &out, std::ostream &err)`：
     先 `isSixDigits(code)`，不合法 `usage(err)` 退 2；再 `resolveRoot`，根为空退 1；快照目录 `<root>/learning/backups/<code>` 不存在或不是目录 → `err << "备份不存在: learning/backups/" << code << '\n'`，退 1，零写入、不建任何目录。存在则按与 `backupLearningTables` 相同的三对路径反向复制（快照里的 `weights.tsv` → `<root>/learning/weights.tsv`、`userdict.txt` → `<root>/userdict.txt`、`typos.tsv` → `<root>/learning/typos.tsv`）：只复制快照里**存在**的文件，逐字节原样（`copy_file` 带 `overwrite_existing`），源父目录不存在时 `create_directories`；快照里没有的表**不动**、也不删。任一复制失败：`err << "恢复失败: " << <目标路径> << '\n'`，退 1。成功时 `out << "restored=learning/backups/" << code << " files=" << copied << '\n'`（`copied` 为实际复制份数 0–3，单行、无多余空格），退 0。
3. `main()` 加两个分派（放在 `diff` 分派之后、末尾 `usage` 之前）：
   - `backups`：只认 `--data-dir <根>` / `--data-dir=<根>`（缺值退 2）；任何其他 `-` 开头参数或多余位置参数 → `usage(std::cerr)` 退 2；调 `runBackups(dataDir, haveDataDir, std::cout, std::cerr)`。
   - `restore`：认 `--data-dir` 两种写法，认一个位置参数 `code`（第二个位置参数退 2、未知 `-` 参数退 2）；`!haveCode || !isSixDigits(code)` → `usage(std::cerr)` 退 2；调 `runRestore(code, dataDir, haveDataDir, std::cout, std::cerr)`。
4. `selftest()` 在现有第 21 条之后追加 4 条断言（`harness.check` 总数 21 → 25，末尾 `total=25 pass=25 fail=0`），夹具全部放 `work` 临时目录里，用已有的 `snapshotRoot` / `readAll` / `writeAll` 与 `runPull` / `runUnbundle` / `runBackups` / `runRestore`：
   - 第 22 条 `backups 列出快照`：在 `dataRoot`（第 19 条已留下 `learning/backups/<code>`）或专门的新根上用 `runPull(..., true, ...)` 造一个快照，再往 `<根>/learning/backups` 里放一个普通文件 `not-a-code.txt`、一个 3 位名字的目录 `123`、再 `runPull(..., true, ...)` 用 `pullBackupCode` 造第二个快照；断言 `runBackups` 退 0、`err` 为空、输出行恰为两个 6 位码按字典序升序（普通文件与 3 位目录都不出现）；对一个干净新根断言 `rc==0`、输出为空、且 `exists(<根>/learning/backups)` 为假（不建目录）。
   - 第 23 条 `restore 还原三份表`：在 `unbundleRoot`（第 19 条后三份表都在、且已有 `--backup` 快照）上，先用 `writeAll` 把三份表内容都改掉并记下快照目录下三份文件的字节，再调 `runRestore(code, root, true, ...)`；断言 `rc==0`、`err` 为空、`out == "restored=learning/backups/<code> files=3\n"`、三份表逐字节等于快照字节。
   - 第 24 条 `restore 未知码退 1`：对已有根的 `snapshotRoot` 记前后，调 `runRestore("999999", root, true, ...)`（先确认该码目录不存在）；断言 `rc==1`、`out` 为空、`err == "备份不存在: learning/backups/999999\n"`、`snapshotRoot` 前后完全相同。
   - 第 25 条 `restore 只还原快照里的文件`：造新根 `restorePartialRoot`，只用 `writeAll` 写 `learning/weights.tsv`，以其导出文件 + 配对码跑 `runPull(..., true, ...)` 得到只有一份文件的快照；再把根里的 `userdict.txt` 与 `learning/typos.tsv` 写成哨兵内容、把 `learning/weights.tsv` 改坏，调 `runRestore`；断言 `rc==0`、`out == "restored=learning/backups/<code> files=1\n"`、`weights.tsv` 还原成快照字节、`userdict.txt` 与 `learning/typos.tsv` 哨兵内容原样未动。
5. `VERSION` 写 `0.3.61`。
6. 新建 `docs/verification/b195.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b195.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=25 pass=25 fail=0`）；
   - `./build/huixin-sync --help` 前 20 行（含 `backups` 与 `restore` 两段）；
   - 真 CLI 演示（`/tmp` 下造根）：`pack` → `pull --code … --backup` → `backups --data-dir`（贴列出该码的原样输出）→ 改坏 `learning/weights.tsv` → `restore <码> --data-dir`（贴 `restored=… files=…` 原样输出与还原后 `sha256sum` / `cmp` 等于快照）；`restore 999999 --data-dir` 贴退出码 1、stdout 0 字节、stderr 原文；`restore abc --data-dir` 贴退出码 2；空数据根 `backups --data-dir` 贴 0 字节输出与退出码 0 且目录未创建；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.61_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.61_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=25 pass=25 fail=0)`，整份 `fail=0`）；
   - `git diff --check` 无输出。
7. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.61`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b195.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改 `pull` / `unbundle` / `diff` / `pack` / `bundle` 的既有输出格式与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现 `/home/<用户>/.` 这类家目录点目录绝对路径。

## 交付物

- `tools/sync.cpp` 的 `backups` / `restore` 实现与 4 条新 selftest 断言；`VERSION` 0.3.61。
- `docs/verification/b195.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 上面第 6 条列的全部原始输出；
  - `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 45 轮，构建最多 6 次。前 10 分钟先建 `docs/verification/b195.md` 骨架，第 8 次 Bash 之前必须改过 `tools/sync.cpp`。

**第 10 分钟前先建 `docs/verification/b195.md` 骨架**（节标题 + 口径写满），
再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
