# 任务：b211——huixin-sync restore --latest 按修改时间还原最新快照（task-b211，Closes #1010）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync` 已经有 `backup` / `backups` / `restore <码>` / `prune` / `status`（b195–b210）。
`status` 与 `prune` 都按快照目录的修改时间认「最新」，但 `restore` 只能手输 6 位码，
想把学习表回滚到最新一份还得先跑 `backups` 或 `status` 抄码；而 `backups --json` 的 `latest`
取的是字典序最后一个码（`tools/sync.cpp:1269` `codes.back()`），多份快照时与 `status` /
`prune` 的「最新」给出的答案会不一样（例如目录 `111111` 比 `222222` 新时，`status` 说最新是
`111111`，`backups --json` 说最新是 `222222`）。

本单两件事，都在 `tools/sync.cpp` 一个文件里：

1. 给 `restore` 加 `--latest`：不带码时按修改时间取最新快照还原，输出格式与 `restore <码>` 相同；
2. 把 `backups --json` 的 `latest` 统一成 `status` / `prune` 的修改时间口径。

## 已核实事实

- `origin/main` = `27863a5`（b210-r2 已合），`VERSION` = `0.3.76`。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 66–69 行：
    `backups [--json] [--data-dir <根>]`（说明「字典序」）、
    `restore <配对码> [--json] [--dry-run] [--data-dir <根>]`。
  - `runBackups` 第 1239–1285 行：第 1269 行 `codes.empty() ? "-" : codes.back()` 取字典序最后码作 `latest`。
  - `runRestore(code, dataDir, hasDataDir, dryRun, json, out, err)` 第 1288–1349 行：入口第 1291 行
    `isSixDigits(code)` 不合法就 `usage(err)` 退 2；快照目录不存在 `err << "备份不存在: learning/backups/" << code` 退 1。
  - `runPrune` 第 1397–1403 行、`runStatus` 第 1480–1486 行的排序都是：
    修改时间降序，时间相同按码字典序升序；`runStatus` 第 1487–1488 行取 `snapshots.front().code` 作 `latest`，
    读时间失败回落 `file_time_type::min()`。
  - `main()` 的 `restore` 分派第 3732–3773 行：第 3766 行 `if (!haveCode || !isSixDigits(code))` 走 `usage(std::cerr)` 退 2。
  - 内置自检现有 59 条（`total=59 pass=59 fail=0`，见 `docs/verification/b210-r2.md`）；其中
    「backups json 列出快照」断言（第 2853–2880 行）造 `111111`/`222222`/`333333` 三个目录并期望
    `latest` 为 `333333`，改成修改时间口径后这条要一起改（用 `std::filesystem::last_write_time`
    把三份时间显式设成不同值，别靠创建顺序碰运气）。
- 仓库约定 `docs/DEVELOPMENT-PROCESS.md` 8.4：`.cc/task-b211.md` → `docs/verification/b211.md`。

## 要做

1. `restore` 分派与实现：
   - 接受 `--latest`（只认完整写法，`--latest=1` 等未知 `-` 参数仍 `usage(std::cerr)` 退 2）。
   - `--latest` 与位置码同时出现退 2；既没码也没 `--latest` 退 2；用法错误时 stdout 零字节。
   - `--latest` 时在 `<根>/learning/backups/` 下只收名字恰为 6 位数字的直接子目录，按
     「修改时间降序、同时间码字典序升序」取第一份（与 `runStatus` 的排序、时间读失败回落一致）。
     快照目录不存在或没有合格的快照目录：`err` 写 `没有可还原的快照: learning/backups\n`，
     退 1，stdout 零字节，不建目录、不写盘。
   - 取到码后复用现有还原逻辑：文本 `restored=learning/backups/<码> files=<N>`，`--json` 单行
     `{"code":"<码>","files":N,"dry_run":true|false}`；`--dry-run` 不写盘；退出码 0/1/2 沿用。
   - `restore <码>` 的现有行为与输出逐字节不变。
2. `backups --json`：`latest` 改成与 `status` 相同的修改时间口径（最新一份；时间相同取码字典序小的；
   空列表仍 `"-"` 退 0；`backups` 文本输出、`codes` 字典序都不变）。建议抽一个共用的小函数给
   `runBackups` 与 `runStatus` 用，别复制两份排序。
3. `usage()`：`restore` 那两行要出现 `--latest` 并说明不带码时取修改时间最新一份；
   其他行与退出码行不动。
4. `--selftest`：从 `total=59` 增至 ≥63 且全绿。新增断言至少覆盖四类：
   ① `restore --latest` 选修改时间最新一份（两份夹具码的字典序与时间序相反，`last_write_time` 显式设时间）；
   ② 快照目录不存在或没有 6 位码目录时退 1、stdout 零字节、不建目录；
   ③ `restore --latest --dry-run` 不写盘（根内容前后一致）；
   ④ `backups --json` 的 `latest` 与 `status --json` 的 `latest` 指向同一码。
   原来的「backups json 列出快照」按新口径改期望值并显式设时间。
5. 新建 `docs/verification/b211.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、
   `## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。`## 3. 原始输出` 贴本分支上真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b211.md`）；
   - `cat VERSION` → `0.3.77`（开工先 `cat VERSION` 现读，在 `0.3.76` 基础上第三位 +1）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整逐条 PASS 行，末行 `total=<N> pass=<N> fail=0`（N ≥ 63）；
   - `./build/huixin-sync --help` 里 `backups` 与 `restore` 两段（含 `--latest`）；
   - 真 CLI 演示（`mktemp -d` 造数据根，写三份学习表并 `backup` 出两份快照，用 `touch -d` 把
     其中字典序小的那份设成更新的修改时间）：
     `restore --latest --dry-run` 指向该码且根文件未变、`restore --latest` 文本输出还原该码、
     `restore --latest --json` 单行与文本一致、`backups --json` 的 `latest` 等于 `status --json` 的
     `latest` 且都是该码、`prune --keep 1 --dry-run` 与 `status` 仍正常；
     空根下 `restore --latest` 退 1 stdout 0 字节且不建 `learning/backups`；
     `restore`（无码无 `--latest`）、`restore 123456 --latest`、`restore --latest=1`、`restore --bogus`
     均退 2 stdout 0 字节；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.77_amd64.deb`，
     `bash scripts/check-deb.sh build/huixin-ime_0.3.77_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为
     `PASS huixin-sync --selftest (total=<N> pass=<N> fail=0)`，
     `PASS huixin-sync --version (huixin-sync 0.3.77)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.77`；`git diff --check` 无输出。
6. `## 4. 结论` 逐条核对上面 1–5 与 #1010 的验收条目，写清每条对应 §3 哪段输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、`CMakeLists.txt`、`scripts/`，不改 `docs/verification/b210*.md` 与其它验收文档。
- 不改其他子命令（`code` / `pack` / `bundle` / `pull` / `unbundle` / `diff` / `backup` / `backups` 文本 / `prune` / `status`）的输出与退出码。
- 不加网络调用、随机数或新的时间戳输出；不引入第三方库。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/` 里不出现家目录点目录绝对路径。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。

## 交付物

1. `tools/sync.cpp`：`restore --latest` 与 `backups --json` 的 `latest` 修改时间口径，`usage()` 与 `--selftest` 同步更新。
2. `VERSION` 由 `0.3.76` 改成 `0.3.77`。
3. 新建 `docs/verification/b211.md`，五节齐全，`## 3. 原始输出` 独立可看懂。
4. `./scripts/build.sh`、`./scripts/build.sh --deb`、`bash scripts/check-cli-selftest.sh`、
   `bash scripts/check-deb.sh build/huixin-ime_0.3.77_amd64.deb` 全部通过。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 8 轮，构建最多 3 次。

- 第 2 次 Bash 之前：`docs/verification/b211.md` 骨架已写出（五节标题齐全）。
- 第 5 次 Bash 之前：`tools/sync.cpp` 的 `--latest` 与 `backups --json` 改动已落地，`cat VERSION` 已改成 `0.3.77`。
- 第 7 次 Bash 之前：`./scripts/build.sh` 与 `./build/huixin-sync --selftest` 已通过，输出已贴进 `## 3. 原始输出`。
- 第 8 次 Bash 之前：`--deb` 与两份检查脚本的输出已贴进文档。
- 到预算还没做完就停，把现状写进 `docs/verification/b211.md` `## 4. 结论`，不硬撑。
