# 任务：huixin-sync backup——给当前学习表打快照并打印配对码（task-b210，Closes #1005）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync` 只在导入时留快照（`pull`/`unbundle --backup`），快照码直接沿用导入包的配对码；用户手动改学习表前想先备份只能自己 `cp -r`。本单补一个 `backup` 子命令：把当前三份学习表原样复制到 `learning/backups/<6位码>/`，打印快照码，之后 `backups` / `restore` / `prune` 都能直接看到它。

## 已核实事实

均在 `origin/main 9c2c80c`（`VERSION=0.3.74`，`tools/sync.cpp` 共 3711 行）上确认：

- `usage()` 里 `backups` 两行在 `:64-65`：
  `  backups [--json] [--data-dir <根>]`
  `                             列出 learning/backups/ 下的快照配对码（字典序）；--json 输出单行 JSON`
  新子命令的用法行插在这两行之前。
- 现有 `backupLearningTables` 在 `:354-390`：
  `int backupLearningTables(const std::string &root, const std::string &code, std::ostream &err)`，
  建 `root/learning/backups/<code>/` 并把存在的那几份表（`learning/weights.tsv`、`userdict.txt`、`learning/typos.tsv`）按原名复制进去；缺的表跳过；返回 `kExitOk`/`kExitFail`。本单直接复用它。
- `runBackups` 在 `:1189`，`runRestore` 在 `:1238`，`runPrune` 在 `:1303`，`runStatus` 在 `:1392`；
  读文件用 `readAll`（`:1477`），解析数据根用 `resolveRoot(dataDir, hasDataDir, err)`（`:328`）；六位码校验用 `isSixDigits`（`:289`）；`digestOf(raw).code` 取 SHA-256 前 8 个十六进制位对 1000000 取模、`%06u` 补零（`:270-287`）。
- `main()` 的 `backups` 分派在 `:3552-3574`：只认 `--json`、`--data-dir <根>`、`--data-dir=<根>`，其余参数 `usage(std::cerr)` 退 `kExitUsage`，末尾 `return runBackups(...)`。新 `backup` 分派照这个形状写在 `:3552` 之前。
- `selftest()` 在 `:1526`，现有 **56** 条断言（`harness.check(` 共 56 处），末行 `total=56 pass=56 fail=0`；
  外层已有 `work`、`dataRoot`（`:1549`）、`exportFile`、`badFile`、`readAll`、`writeAll`；最后一条断言 56（`code json 坏头行零字节`）结束于 `:3259`，`:3261` 是 `std::filesystem::remove_all(work, ec);`。新断言追加在 `:3259` 之后、`:3261` 之前。
- `docs/verification/b209.md` 记录：`./build/huixin-sync --selftest` 末行 `total=56 pass=56 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 56 → 59，`check-cli-selftest.sh` 整份计数仍是 36，`check-deb.sh` 仍是 39。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.74` → `0.3.75`）。

## 要做

1. `usage()`：在 `:64` 前插入两行
   `  backup [--json] [--data-dir <根>]`
   `                             给当前三份学习表打一份快照到 learning/backups/<配对码>/；--json 输出单行 JSON`
   其余行原样不动。
2. 在 `runBackups`（`:1189`）之前加 `runBackup(const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`：
   - `resolveRoot` 拿根，空则退 `kExitFail`；
   - 按固定顺序读取 `learning/weights.tsv`、`userdict.txt`、`learning/typos.tsv` 的原始字节（用 `readAll`，不存在的按空串），拼成 `material`；三份都不存在（三份原始字节长度和为 0 且文件均不存在）时 `err << "没有可备份的学习表: " << root << '\n'` 退 `kExitFail`，**不建任何目录、stdout 零字节**；
   - 快照码 = `digestOf(material).code`；
   - 调 `backupLearningTables(root, code, err)`，失败退 `kExitFail`；
   - `files` = 实际存在的表份数（0–3）；文本输出 `code=<码> files=<files> bytes=<material.size()>` 加换行，JSON 输出
     `{"code":"<码>","files":<files>,"bytes":<material.size()>,"path":"learning/backups/<码>"}` 加换行。同一内容再跑一次得到同一码、退出码 0。
3. `main()`：在 `:3552` 的 `if (command == "backups")` 之前加 `backup` 分派，参数解析与 `backups` 完全同形（只认 `--json`、`--data-dir`、`--data-dir=`；其他参数含位置参数一律 `usage(std::cerr)` 退 `kExitUsage`、stdout 零字节），末尾 `return runBackup(dataDir, haveDataDir, json, std::cout, std::cerr);`。
4. `selftest()`：在 `:3259` 之后、`:3261` 之前追加 3 条断言（总数 56 → 59，末行应为 `total=59 pass=59 fail=0`）：
   - 第 57 条 `backup 文本打快照并打印码`：新根 `work + "/backup-root"`，用 `writeAll` 写三份表（`learning/weights.tsv` 用 `std::string(kWeightsHeader) + "\n" + fixtureBody`、`userdict.txt` 写 `"# 注释\n会心\thuixin\n"`、`learning/typos.tsv` 写 `"\nhuixn\t会心\n"`）；调 `runBackup(backupRoot, true, false, out, err)`；`material` 按顺序拼三份 `readAll`；期望 `"code=" + digestOf(material).code + " files=3 bytes=" + std::to_string(material.size()) + "\n"`；断言 `rc == kExitOk`、`err` 空、`out.str() == expected`，且 `work + "/backup-root/learning/backups/" + code + "/weights.tsv"` 与源逐字节相同。
   - 第 58 条 `backup json 列出四项摘要`：同一根再调 `runBackup(backupRoot, true, true, out, err)`；期望 `"{\"code\":\"" + code + "\",\"files\":3,\"bytes\":" + std::to_string(material.size()) + ",\"path\":\"learning/backups/" + code + "\"}\n"`；断言 `rc == kExitOk`、`err` 空、`out.str() == expected`、`out.str()` 恰一个换行且在末尾。
   - 第 59 条 `backup 空根失败零字节`：新根 `work + "/backup-empty-root"`（只 `create_directories` 根，不写表）；调 `runBackup(emptyRoot, true, true, out, err)`；断言 `rc == kExitFail`、`out` 空、`err` 非空、`work + "/backup-empty-root/learning"` 不存在。detail 贴 rc/out/err。
5. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（本轮为 `0.3.75`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b210.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改 `code` / `pack` / `bundle` / `pull` / `unbundle` / `diff` / `backups` / `restore` / `prune` / `status` 的现有输出格式、参数与退出码；不改 `backupLearningTables` 的行为；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现家目录点目录绝对路径。

## 交付物

1. `tools/sync.cpp`：`usage()` 的 backup 两行、`runBackup`、`main()` 的 `backup` 分派、3 条新断言。
2. `VERSION` 第三位 +1（`0.3.75`）。
3. 新建 `docs/verification/b210.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b210.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=59 pass=59 fail=0`）；
   - `./build/huixin-sync --help` 完整输出（含新的 `backup [--json] [--data-dir <根>]` 两行）；
   - 真 CLI 演示（`mktemp -d` 造数据根：写 `learning/weights.tsv` 两行有效权重、`userdict.txt` 一行、`learning/typos.tsv` 一行）：
     - `backup --data-dir <根>` 贴文本行 `code=… files=3 bytes=…` 与退出码 0；
     - `backup --data-dir <根> --json` 贴单行 JSON 与退出码 0（码、份数、字节数与实算一致）；
     - 同一根再跑一次贴同一个码（幂等）；
     - `backups --data-dir <根>` 列表里出现该码；
     - `restore <码> --dry-run --data-dir <根>` 贴 `restored=learning/backups/<码> files=3` 与退出码 0；
     - `prune --keep 1 --data-dir <根>` 后 `backups` 仍列出该码（只 1 份）；
     - 空根（`mktemp -d` 不写表）`backup --data-dir <空根> --json` 贴退出码 1、stdout 0 字节、stderr 非空，且空根下没有新目录；
     - `backup --data-dir`（缺值）贴退出码 2、stdout 0 字节；
     - `backup extra --data-dir <根>`（多余位置参数）贴退出码 2、stdout 0 字节；
     - `backup --json=1 --data-dir <根>` 贴退出码 2、stdout 0 字节；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.75_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.75_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=59 pass=59 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
4. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.75`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 18 轮，构建最多 3 次。第 3 次 Bash 之前先写出 `docs/verification/b210.md` 骨架；第 8 轮之前必须已改过 `tools/sync.cpp` 的 `runBackup`。到预算没做完就停，把现状写进文档，不硬撑。
