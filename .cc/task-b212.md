# 任务：b212——huixin-sync backup --dry-run：只预览快照码、份数与字节数，不建目录不写盘（task-b212，Closes #1013）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync` 的 `restore` 与 `prune` 都有 `--dry-run`，`backup` 一跑就在 `learning/backups/<码>/` 建目录并复制三份学习表；想先看会打出什么配对码、几份表、多少字节，只能真跑一次再手动清掉。本单给 `backup` 加 `--dry-run`：照常读三份表算出 `code` / `files` / `bytes`，但不建目录、不写盘。

## 已核实事实

- `origin/main` = `c87f09e`（b211 已合），`VERSION` = `0.3.77`，`tools/sync.cpp` 共 4082 行。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 64–65 行：
    `  backup [--json] [--data-dir <根>]`
    `                             给当前三份学习表打一份快照到 learning/backups/<配对码>/；--json 输出单行 JSON`
  - `runBackup` 第 1193–1236 行，签名
    `int runBackup(const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`：
    读 `learning/weights.tsv`、`userdict.txt`、`learning/typos.tsv` 拼 `material` 算 `files`/`bytes`，
    第 1223 行 `const std::string code = digestOf(material).code;`，
    第 1224 行调 `backupLearningTables(root, code, err)`（第 356–389 行，会 `create_directories`），
    第 1227–1234 行打印：`--json` 为
    `{"code":"<码>","files":N,"bytes":M,"path":"learning/backups/<码>"}`，文本为
    `code=<码> files=<N> bytes=<M>`；`files == 0` 时第 1220 行 `err << "没有可备份的学习表: " << root << '\n'` 退 `kExitFail`。
  - `main()` 的 `backup` 分派第 3890–3913 行：只认 `--json`、`--data-dir <根>`、`--data-dir=<根>`，其余参数 `usage(std::cerr)` 退 `kExitUsage`，末尾 `return runBackup(dataDir, haveDataDir, json, std::cout, std::cerr);`。
  - `readAll` 在第 1190 行有前向声明；`resolveRoot` 在 330 行；`digestOf` 在 272 行。
- `selftest()` 现有 **64** 条断言（`grep -c 'harness.check(' tools/sync.cpp` = 64），末行 `total=64 pass=64 fail=0`；
  backup 三条在 3350–3428 行（57 文本、58 json 四项摘要、59 空根失败零字节）；最后一条断言 64
  （`backups json 的 latest 与 status json 一致`）结束于 3597 行，3599 行是 `std::filesystem::remove_all(work, ec);`。
  新断言追加在 3597 行之后、3599 行之前。
- `docs/verification/b211.md` 记录：`./build/huixin-sync --selftest` 末行 `total=64 pass=64 fail=0`；
  `scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 64 → 68，`check-cli-selftest.sh` 整份计数仍是 36，`check-deb.sh` 仍是 39。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.77` → `0.3.78`）。

## 要做

1. `usage()` 第 64 行改成
   `  backup [--json] [--dry-run] [--data-dir <根>]`
   第 65 行说明改成
   `                             给当前三份学习表打一份快照到 learning/backups/<配对码>/；--dry-run 只预览不写盘；--json 输出单行 JSON`
   其余行原样不动。
2. `runBackup` 增加 `bool dryRun` 参数（放在 `json` 之后、两个流之前）：
   - 读三份表、算 `files`/`bytes`/`code` 与空根报错逻辑不变；
   - 仅当 `!dryRun` 时调 `backupLearningTables(root, code, err)`；`dryRun` 时不建目录、不写盘；
   - 文本输出两种模式相同：`code=<码> files=<files> bytes=<bytes>` 加换行；
   - `--json`：`!dryRun` 时输出逐字节不变（含 `"path"`）；`dryRun` 时输出单行
     `{"code":"<码>","files":<files>,"bytes":<bytes>,"dry_run":true}` 加换行（不写 `path`）；
   - 退出码沿用：0 成功、1 读写失败或无表、2 用法错误。
3. `main()` 的 `backup` 分派：认 `--dry-run`（只认完整写法；`--dry-run=1` 等未知 `-` 参数仍 `usage(std::cerr)` 退 2，stdout 零字节），把 `dryRun` 传给 `runBackup`。
4. `--selftest`：从 `total=64` 增至 68 且全绿。新增四条断言：
   ① `backup --dry-run` 文本输出与真备份相同且不建 `learning/backups`（根目录前后 `snapshotRoot` 一致）；
   ② `backup --dry-run --json` 恰为单行 `{"code":"<码>","files":3,"bytes":<M>,"dry_run":true}` 且单尾换行、不写盘；
   ③ 空根下 `backup --dry-run` 退 1、stdout 零字节、stderr 非空、不建 `learning`；
   ④ 同一夹具先 dry-run 再真备份，两侧 `code` 与 `files`/`bytes` 相同，dry-run 后目录不存在、真备份后快照文件内容正确。
5. 新建 `docs/verification/b212.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、
   `## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。`## 3. 原始输出` 贴本分支上真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b212.md`）；
   - `cat VERSION` → `0.3.78`（开工先 `cat VERSION` 现读，在 `0.3.77` 基础上第三位 +1）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整逐条 PASS 行，末行 `total=68 pass=68 fail=0`；
   - `./build/huixin-sync --help` 里 `backup` 两行（含 `--dry-run`）；
   - 真 CLI 演示（`mktemp -d` 造数据根，写三份学习表）：
     `backup --dry-run --data-dir <根>` 文本输出、`find <根>` 证明没建 `learning/backups`；
     `backup --dry-run --json --data-dir <根>` 与 `backup --json --data-dir <根>` 输出（前者含 `"dry_run":true` 无 `path`，后者含 `path`）；
     随后真 `backup --data-dir <根>` 的 `code`/`files`/`bytes` 与 dry-run 相同且快照目录出现；
     空根 `backup --dry-run --data-dir <空根>` 退 1、stdout 0 字节、`find <空根>` 无 `learning`；
     `backup --dry-run=1`、`backup --bogus` 退 2、stdout 0 字节；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.78_amd64.deb`，
     `bash scripts/check-deb.sh build/huixin-ime_0.3.78_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为
     `PASS huixin-sync --selftest (total=68 pass=68 fail=0)`，
     `PASS huixin-sync --version (huixin-sync 0.3.78)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.78`；`git diff --check` 无输出。
6. `## 4. 结论` 逐条核对上面 1–5 与 #1013 的验收条目，写清每条对应 §3 哪段输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、`CMakeLists.txt`、`scripts/`，不改 `docs/verification/b2*.md` 与其它验收文档。
- 不改其他子命令（`code` / `pack` / `bundle` / `pull` / `unbundle` / `diff` / `backups` / `restore` / `prune` / `status`）的输出与退出码；不带 `--dry-run` 的 `backup` 输出逐字节不变。
- 不加网络调用、随机数或新的时间戳输出；不引入第三方库。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/` 里不出现家目录点目录绝对路径。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。

## 交付物

1. `tools/sync.cpp`：`backup --dry-run`、`usage()` 与 `--selftest` 同步更新（总数 68）。
2. `VERSION` 由 `0.3.77` 改成 `0.3.78`。
3. 新建 `docs/verification/b212.md`，五节齐全，`## 3. 原始输出` 独立可看懂。
4. `./scripts/build.sh`、`./scripts/build.sh --deb`、`bash scripts/check-cli-selftest.sh`、
   `bash scripts/check-deb.sh build/huixin-ime_0.3.78_amd64.deb` 全部通过。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 8 轮，构建最多 3 次。

- 第 2 次 Bash 之前：`docs/verification/b212.md` 骨架已写出（五节标题齐全）。
- 第 5 次 Bash 之前：`tools/sync.cpp` 的 `--dry-run` 改动与四条新断言已落地，`cat VERSION` 已改成 `0.3.78`。
- 第 7 次 Bash 之前：`./scripts/build.sh` 与 `./build/huixin-sync --selftest` 已通过，输出已贴进 `## 3. 原始输出`。
- 第 8 次 Bash 之前：`--deb` 与两份检查脚本的输出已贴进文档。
- 到预算还没做完就停，把现状写进 `docs/verification/b212.md` `## 4. 结论`，不硬撑。
