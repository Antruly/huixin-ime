# 任务：b241——pull --quiet 配合 --backup / --keep 只输出一行汇总（task-b241，Closes #1100）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync pull --backup` 文本模式打两行：首行导入计数 `added=… merged=… bad=…`，第二行 `backup=learning/backups/<码>`（带 `--keep` 时还带 `kept=… pruned=…`）；`--from-backup` 模式同样两行。脚本只想取一行汇总时得自己拼。本单按 b240（`backup --quiet`）同一口径给 `pull` 补 `--quiet`：与 `--backup` 同用时文本合并成一行；不带 `--backup` 时输出逐字节不变；JSON 本就单行，加不加 `--quiet` 逐字节相同；`--quiet` 只认精确字面量、可重复、顺序不限，与 `--json` / `--backup` / `--keep` / `--verify` / `--from-backup` / `--data-dir` 任意组合。

## 已核实事实

- `origin/main` = `94fa41c`（b240 已合，`VERSION=0.3.106`，`./build/huixin-sync --selftest` 末行为 `total=180 pass=180 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.107`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 184）。
- `tools/sync.cpp`（`origin/main`，13423 行；动手前按函数名/文案 grep 复核，合入后行号整体有位移）：
  - `usage()` 里 `pull` 两行在第 59–60 行：第 59 行 `"  pull <导出文件> --code <6位> | --from-backup <配对码>|latest [--json] [--data-dir <根>] [--backup] [--keep <N>] [--verify]\n"`，第 60 行说明以「…`--backup` 导入前先给当前学习表打一份快照…输出 backup= 行/键；`--keep` 仅与 `--backup` 同用…；`--json` 输出单行 JSON」结尾。其它子命令行一律不动。
  - `runPull` 定义在第 478–548 行：`int runPull(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool backup, bool json, std::ostream &out, std::ostream &err, int keep = 0)`。
    - 文本分支第 536–547 行：先 `out << "added=" << stats.added << " merged=" << stats.merged << " bad=" << stats.bad << '\n';`，`if (backup)` 时再 `out << "backup=learning/backups/" << code;`，`keep > 0` 时追加 `out << " kept=" << kept << " pruned=" << pruned.size();`，最后 `out << '\n';`。
    - JSON 分支第 525–535 行：`{"added":…,"merged":…,"bad":…`，`backup` 时追加 `,"backup":"learning/backups/<码>"`，`backup && keep > 0` 时追加 `,"keep":N,"kept":K,"pruned":P`，末行 `}\n`。
  - `runPullFromBackup` 定义在第 805–902 行：`int runPullFromBackup(const std::string &backupCode, const std::string &dataDir, bool hasDataDir, bool backup, bool verify, bool json, std::ostream &out, std::ostream &err, int keep = 0)`。JSON 分支第 879–889 行、文本分支第 890–900 行，形状与 `runPull` 相同，但第二行/JSON 的备份码用 `newBackupCode`（当前表摘要）。
  - `runPullCommand` 定义在第 905–1030 行：参数解析循环里 `--backup` 在 963 行、`--verify` 在 965 行、`--json` 在 967 行，未知 `-` 开头参数在 969–971 行走 `usage(err)` 退 2；第 1004 行 `if (keep > 0 && !backup)` 退 2；第 1008 行 `if (haveFromBackup)`，第 1017–1018 行调 `runPullFromBackup(..., keep)`；第 1028–1029 行调 `runPull(..., keep)`。
  - `main()` 的 `pull` 分派在第 13183–13194 行：把 `argv[2..]` 收成 `std::vector<std::string> args` 后调 `runPullCommand(args, std::cout, std::cerr)`。
  - 现有 pull 相关自检：145 在第 10551 行起（`pull --backup --keep 文本裁剪只留最近 N 份`）、146 在第 10652 行起（`--json` 追加键且 `keep=0` 不变）、147 在第 10740 行起（非法 `--keep` 退 2）、148 在第 10808 行起（`--from-backup --backup --keep` 文本与 JSON 裁剪）。夹具写法可直接复用：`writeAll` 造三份当前表 + 导出文件 + 旧快照目录、`std::filesystem::last_write_time` 错开时间、`pickOld` 生成旧快照码、`runPull(exportPath, exportCode, root, true, true, false, out, err, 2)` 直调。
  - `selftest()` 末条断言 180 到第 13129 行结束，第 13131 行 `std::filesystem::remove_all(work, ec);`，第 13132–13133 行打印 `total=`。新断言 181–184 追加在 180 块之后、`remove_all` 之前。
- 现有 `./build/huixin-sync pull <任意文件> --code 123456 --backup --quiet --data-dir <根>` 把 `--quiet` 当未知参数：`usage(std::cerr)` 退 2、stdout 零字节（实测 rc=2，stdout 0 字节，stderr 6069 字节）。
- 现有文本口径：`pull <导出文件> --code <码>` 文本一行 `added=<a> merged=<m> bad=<b>\n`；`--backup` 再加第二行 `backup=learning/backups/<新码>\n`；`--backup --keep 2` 第二行 `backup=learning/backups/<新码> kept=<k> pruned=<p>\n`；`--from-backup` 同形（码为 `newBackupCode`）；`--json` 始终单行。

## 要做

1. `usage()` 第 59–60 行：第 59 行用法在 `[--keep <N>]` 后加 `[--quiet]`（变为 `"  pull <导出文件> --code <6位> | --from-backup <配对码>|latest [--json] [--data-dir <根>] [--backup] [--keep <N>] [--quiet] [--verify]\n"`），第 60 行说明末尾（`--json 输出单行 JSON` 之前或之后紧邻）补「；--quiet 配合 --backup：文本只输出一行汇总（added=… merged=… bad=… backup=… …）」；其它子命令用法与说明不动。
2. `runPull` 签名在 `keep` 之后加 `bool quiet = false`（既有调用点保持默认行为）；`runPullFromBackup` 同样加 `bool quiet = false`：
   - 文本 + `backup` + `quiet`：只输出一行 `added=<a> merged=<m> bad=<b> backup=learning/backups/<码>[ kept=<k> pruned=<p>]\n`（等于不带 `quiet` 时两行用单个空格拼接、去掉首行换行后在末尾保留 `\n`；`--from-backup` 的码仍为 `newBackupCode`）；
   - 文本 + 非 `backup` + `quiet`：与不带 `quiet` 逐字节一致（本就一行）；
   - 不带 `quiet`：文本输出逐字节不变（`--backup` 仍两行）；
   - JSON 分支：无论 `quiet` 与否逐字节不变（本就单行，不删字段）。
3. `runPullCommand`（第 905–1030 行）：加 `bool quiet = false;` 与 `else if (arg == "--quiet") { quiet = true; }`；只认精确字面量（`--quiet=1` 落未知参数分支退 2、stdout 零字节），可重复幂等、顺序不限；`--from-backup` 与文件模式两条路径都把 `quiet` 透传给对应函数；`keep > 0 && !backup` 仍退 2，`--verify` 的文件模式仍退 2，行为不变。
4. `--selftest` 在现读基数上 +4 条（现为 180 → 184），夹具放 `work` 下独立子目录，编号 181–184：
   ① 文件模式 `--backup --keep 2 --quiet`：照 145 的写法造两个同构独立根（三份当前表 + 同一份导出文件 + 三个按时间排序的旧快照目录），一侧 `runPull(exportPath, exportCode, root, true, true, false, out, err, 2, true)`、另一侧不带 quiet 同一调用；两者都退 0、stderr 空；quiet 输出恰为一行（换行符个数为 1），且与不带 quiet 的两行输出把第一个 `\n` 换成空格后逐字节相等；两棵根 `learning/backups` 目录项集合一致、weights/userdict/typos 字节与预期一致；
   ② 无 `--backup` 与 JSON 口径（每次调用各用独立同构根，导入会改表，别在同一根里连跑两次）：`runPull(..., backup=false, quiet=true)` 与不带 quiet 输出逐字节相同；`runPull(..., backup=true, keep=2, quiet=true)` 与不带 quiet 的 JSON 逐字节相同；`runPull(..., backup=false, quiet=true)` 与不带 quiet 的 JSON 逐字节相同；
   ③ `--from-backup` 路径：造一个合法快照（weights.tsv 内容算出六位码，作为目录名）与两个同构当前根，`runPullFromBackup(code, root, true, true, false, out, err, 2, true)` 与不带 quiet 的调用（另一根）比较：quiet 一行且等于两行空格拼接；不带 `--backup` 的 from-backup quiet/非 quiet 逐字节相同；JSON 相同；`verify=true` + `--quiet`（快照未被篡改）退 0 且输出与不带 `--verify` 的 quiet 相同；篡改快照后 `verify=true` + `--quiet` 仍退 3、stderr 非空、当前表字节不变；
   ④ 参数面（可用 `runPullCommand` 直调，也可以照 180 的 `/proc/self/exe` + `std::system` 起子进程，各用独立根）：`pull <导出文件> --code <码> --backup --keep 2 --quiet --data-dir <根>` 退 0、stdout 恰一行且与期望相等、stderr 空；`pull <导出文件> --code <码> --backup --quiet=1 --data-dir <根>` 退 2、stdout 零字节、stderr 非空且根下文件清单未变；`--quiet --quiet`（重复）与单次输出相同；`--quiet` 放最前（`--quiet --backup --keep 2`）与放最后输出相同；不带 `--quiet` 的 `pull ... --backup --keep 2` 仍是两行旧口径；`pull ... --quiet`（无 `--backup`）退 0 且与不带 `--quiet` 逐字节相同；`pull ... --keep 2 --quiet`（无 `--backup`）仍退 2。既有 180 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.106` → `0.3.107`）。
6. **编译时长（硬）**：上一轮 PR #1102 功能全过，但 `build (ubuntu-24.04)` 停在「编译」>17 分钟被取消——原因已定位：g++-13 `-O3` 编译 `tools/sync.cpp`，origin/main 只要 31s，加了 183 号断言块（约 174 行、`setupRoot` 大 lambda 在块内被调 7 次、另有 `liveCode`/`pickOld` 等 lambda）后 >400s 未出 .o；删掉 183 块立刻回到 33s，`-O1` 也只要 43s。修法：把 181–184 四条新断言各自拆成 `selftest()` 外的独立函数（例：`static bool selftestPullQuietText(const std::filesystem::path &work, std::string &detail)` 之类，返回 bool、detail 带失败信息，`selftest()` 里各调一次后 `harness.check(...)`）；块内大 lambda 不得在同一函数里被多处调用（`setupRoot`/`buildFixture` 这类要么改成普通静态函数只编译一份，要么改成调用一次循环复用）。硬指标：本机 g++-13 `-O3 -DNDEBUG -std=c++20` 单编 `tools/sync.cpp` ≤120 秒，且与 origin/main 的 31s 同量级。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b241.md` 之外的文件；不改其它子命令用法与行为；不改不带 `--quiet` 时 `pull` 的任何输出（文本两行/一行、JSON、`--from-backup`、`--verify`、错误路径）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 不在 `selftest()` 巨型函数里继续堆大 lambda；不把大 lambda 在同一个函数里重复调用（会触发 GCC 13 `-O3` 优化爆炸，24.04 CI 直接拖死）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/sync.cpp` 的 `usage()` pull 两行、`runPull` 与 `runPullFromBackup` 的 `quiet` 参数与文本合并分支、`runPullCommand` 的 `--quiet` 解析与透传、4 条新 `--selftest` 断言（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（现为 `0.3.106` → `0.3.107`）。
- `docs/verification/b241.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b241.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `pull` 两行（含 `--quiet` 说明）；
  - 真 CLI 演示（`mktemp -d` 造含三份表与旧快照目录的数据根，先 `pack`/`bundle` 或 `code` 得到导出文件与码）：`pull <导出文件> --code <码> --backup --keep 2` 原文（两行）；独立同构根 `pull ... --backup --keep 2 --quiet` 原文（仅一行）；`pull ... --json --backup --keep 2` 与加 `--quiet` 各一行原文（逐字节相同）；`pull ... --quiet`（无 `--backup`）一行原文；`pull ... --from-backup latest --backup --quiet` 一行原文；`pull ... --backup --quiet=1` 的退出码与 `wc -c` stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 sync 的 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)` 与 `PASS huixin-sync --version (huixin-sync <新版本>)` 两行；
  - `git diff --check` 无输出；
  - **GCC 13 编译计时（硬）**：本机取 g++-13（apt download 即可，不需要 root，不要 apt install）后单编 `tools/sync.cpp` 的 `time` 输出，必须 ≤120 秒。取法：

    ```bash
    mkdir -p /tmp/gcc13/debs && cd /tmp/gcc13/debs
    apt-get download gcc-13-x86-64-linux-gnu g++-13-x86-64-linux-gnu \
      cpp-13-x86-64-linux-gnu gcc-13-base libstdc++-13-dev libgcc-13-dev
    for d in *.deb; do dpkg-deb -x "$d" /tmp/gcc13/root; done
    ```

    计时命令（在仓库根执行）：

    ```bash
    time /tmp/gcc13/root/usr/bin/g++-13 -O3 -DNDEBUG -std=c++20 \
      -isystem /tmp/gcc13/root/usr/include/c++/13 \
      -isystem /tmp/gcc13/root/usr/include/x86_64-linux-gnu/c++/13 \
      -I src -isystem "$HOME/.local/opt/huixin-deps/usr/include" \
      -c tools/sync.cpp -o /tmp/sync-gcc13.o
    ```

    参照：origin/main 的 `tools/sync.cpp` 是 31s；上一轮 PR 是 >400s。
- `## 4. 结论` 一节逐条核对上面 1–6 与 #1100 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b241.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
