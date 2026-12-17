# 任务：huixin-sync status --json——单行 JSON 输出（task-b198，Closes #968）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b197 给 `huixin-sync` 加了只读的 `status`，输出四行 `weights=…` / `suppressions=…` / `backups=…` / `latest=…`。脚本和面板要消费它只能按行切 `key=value`，多一个字段就得改解析。本单给 `status` 加 `--json` 开关，口径不变、只把输出换成单行 JSON；不带开关时四行输出逐字节不变。

## 已核实事实

均在 `origin/main 5e795c9`（`VERSION=0.3.63`，`tools/sync.cpp` 共 2890 行）上确认：

- `usage()` 在 `:49`，到 `:74` 结束。`status` 两行在 `:70-:71`：`  status [--data-dir <根>]\n` 与 `                             只读汇总权重条数、抑制条数与快照数（不写盘）\n`；`--data-dir <目录>` 行在 `:72`、退出码行在 `:73`。
- 退出码常量 `kExitOk/kExitFail/kExitUsage/kExitMismatch` 在 `:36-:39`。
- `runStatus(const std::string &dataDir, bool hasDataDir, std::ostream &out, std::ostream &err)` 在 `:1295-:1348`（注释行 `:1295`，函数体 `:1296` 起）：`resolveRoot` 空根时写 `找不到数据目录：给 --data-dir` 到 `err` 并退 `kExitFail`；`loadLocalWeightTables(root, entries, suppressions)` 取两个 `std::map` 的 `size()`；快照扫 `<root>/learning/backups` 直接子条目，`is_directory` 且 `isSixDigits(name)` 才计数，时间读失败按 `file_time_type::min()`，按「修改时间降序、同时间配对码升序」排序，`latest` 为空时 `-`；结尾四行 `out << "weights=" …` 到 `out << "latest=" << latest << '\n'`；返回 `kExitOk`。
- `selftest()` 从 `:1423` 起，现有 **32** 条断言（`harness.check` 共 32 处），`runStatus` 现有 3 个调用点：`:2420`（空根，断言 30）、`:2473`（权重与快照，断言 31）、`:2490`（根为空退 1，断言 32）；断言 32 的块在 `:2484-:2493`，之后 `:2495` 是 `std::filesystem::remove_all(work, ec);`，`:2496-:2497` 打 `total=… pass=… fail=…`，`remove_all` 前是追加新断言的落点。
- `main()` 的 `status` 分派在 `:2866-:2887`：只认 `--data-dir <根>` / `--data-dir=<根>`（缺值 → `usage(std::cerr)` 退 `kExitUsage`）；else 分支 `usage(std::cerr)` 退 `kExitUsage`；`:2886` 是 `return runStatus(dataDir, haveDataDir, std::cout, std::cerr);`。末尾 `usage(std::cerr); return kExitUsage;` 在 `:2888-:2889`，文件到 `:2890` 结束。
- 夹具写法可照断言 31（`:2436` 起的 `statusRoot`）：`writeAll(path, content)` 写文件、`snapshotRoot(root)` 取整棵树的路径+内容快照对比只读、`kWeightsHeader` 为 `# huixin-weights v1`，权重行 9 列制表符分隔，第 8 列（下标 7）等于 `suppress` 的行算抑制。
- b197 验收文档（`docs/verification/b197.md`）记录：`./build/huixin-sync --selftest` 末行 `total=32 pass=32 fail=0`；`scripts/check-cli-selftest.sh` 里 sync 一行为 `PASS huixin-sync --selftest (total=32 pass=32 fail=0)`、整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- CI `version-bump` 对 `tools/` 不强制，但仓库惯例每个进 main 的 PR 第三位 +1（`0.3.63` → `0.3.64`）。
- 新增断言后 sync 自检总数应为 32 → 34，`check-cli-selftest.sh` 的整份计数仍是 36（该脚本按工具条数计，不随内部断言数变），`check-deb.sh` 仍是 39。

## 要做

1. `usage()`：把 `:70-:71` 两行改成（其余行与退出码行原样不动）：
   - `  status [--json] [--data-dir <根>]\n`
   - `                             只读汇总权重条数、抑制条数与快照数（不写盘）；--json 输出单行 JSON\n`
2. `runStatus` 加一个 `bool json` 形参，放在 `hasDataDir` 之后、`out` 之前：
   `int runStatus(const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`。
   - 统计逻辑与错误处理（`resolveRoot` 空根、错误文案、返回码）完全照旧，不动快照口径与排序。
   - `json == false`：原样输出原来的四行，逐字节不变。
   - `json == true`：只输出一行加换行，键序、引号、标点、数字与下面完全一致，不留空格：
     `{"weights":<entries.size()>,"suppressions":<suppressions.size()>,"backups":<snapshots.size()>,"latest":"<latest>"}\n`
     其中 `latest` 无快照时填 `-`（即 `"latest":"-"`）；`<n>` 用十进制无引号。成功仍返回 `kExitOk`。只在原有 `if (root.empty())` 之后决定输出形式，空根时 stdout 仍为零字节、stderr 原文不变、退 `kExitFail`。
3. `main()` 的 `status` 分派（`:2866-:2887`）：在参数循环里加 `--json` 分支，置 `bool json = false;` 为真（可出现在任意位置，重复出现照常接受）；`--data-dir` 与 `--data-dir=` 照旧；其余任何参数（含 `--json=1`、多余位置参数）仍 `usage(std::cerr)` 退 `kExitUsage`。最后调用 `runStatus(dataDir, haveDataDir, json, std::cout, std::cerr)`。别的子命令分派一律不动。
4. `selftest()`：
   - 把现有 3 个 `runStatus` 调用点（`:2420`、`:2473`、`:2490`）补一个 `false` 形参，期望输出与断言名一字不改。
   - 在断言 32 的块之后、`std::filesystem::remove_all(work, ec);` 之前追加 2 条断言（总数 32 → 34，末行应为 `total=34 pass=34 fail=0`）：
     - 第 33 条 `status --json 空根计数为零`：新根 `statusJsonEmptyRoot`（`work + "/status-json-empty-root"`，不预建目录），调 `runStatus(statusJsonEmptyRoot, true, true, out, err)`；断言 `rc == kExitOk`、`err` 为空、`out == "{\"weights\":0,\"suppressions\":0,\"backups\":0,\"latest\":\"-\"}\n"`、`std::filesystem::exists(statusJsonEmptyRoot + "/learning", ec)` 为假。`harness.check("status --json 空根计数为零", ok, detail)`，detail 贴 rc/out/err 与 learningExists。
     - 第 34 条 `status --json 权重与快照计数`：新根 `statusJsonRoot`（`work + "/status-json-root"`），用 `writeAll` 写 `statusJsonRoot + "/learning/weights.tsv"`，内容为 `# huixin-weights v1` 头行加两行（制表符分隔）：
       - `nihao\t你好\t0.3000\t3\t2\t2026-01-01T00:00:00\t2026-01-02T00:00:00\tselect\t0`
       - `nihao\t你号\t0.0500\t1\t1\t2026-01-01T00:00:00\t2026-01-02T00:00:00\tsuppress\t0`
       再在 `statusJsonRoot + "/learning/backups/444444"` 下用 `writeAll` 写一份 `weights.tsv`（内容随意，如 `# 444444\n`）；另放一个普通文件 `statusJsonRoot + "/learning/backups/notes.txt"` 和一个非 6 位数字目录 `.../backups/123/weights.tsv`，验证跳过。先取 `before = snapshotRoot(statusJsonRoot)` 再调 `runStatus(statusJsonRoot, true, true, out, err)`，跑完取 `after`；断言 `rc == kExitOk`、`err` 为空、`out == "{\"weights\":1,\"suppressions\":1,\"backups\":1,\"latest\":\"444444\"}\n"`、`before == after`、夹具写入成功。断言名 `status --json 权重与快照计数`，失败 detail 贴 rc/out/err/fixtureOk/same。
   - 不要改已有断言的期望文本，不要改 `Harness`。
5. `VERSION` 写 `0.3.64`。
6. 新建 `docs/verification/b198.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b198.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=34 pass=34 fail=0`）；
   - `./build/huixin-sync --help` 前 28 行（含新的 `status [--json]` 两行）；
   - 真 CLI 演示（`/tmp` 下造根）：空根 `status --json --data-dir <空根>` 贴单行原文与退出码 0，并 `ls -a <空根>` 证明没有建出 `learning`；造根 `<根>/learning/weights.tsv`（同上两行，用 `printf` 写制表符）与 `<根>/learning/backups/444444/weights.tsv`，分别跑 `status --data-dir <根>`（贴四行原文，退出码 0，证明不带开关不变）与 `status --json --data-dir <根>`（贴单行原文，退出码 0，期望 `{"weights":1,"suppressions":1,"backups":1,"latest":"444444"}`）；`status --json --data-dir <根> bogus` 与 `status --json --data-dir` 各贴退出码 2、stdout 0 字节；`status --json --data-dir=`（空根）贴退出码 1 与 stderr 原文 `找不到数据目录：给 --data-dir`（stdout 0 字节）；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.64_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.64_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=34 pass=34 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
7. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.64`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b198.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改不带 `--json` 时 `status` 的任何输出字节；不改其他子命令（`pull` / `unbundle` / `diff` / `pack` / `bundle` / `backups` / `restore` / `prune` / `code`）的输出格式、参数与退出码；不加网络调用；不加时间戳/随机数；不引第三方 JSON 库（手写这一行即可）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现 `/home/<用户>/.` 这类家目录点目录绝对路径。

## 交付物

- `tools/sync.cpp` 的 `status --json` 实现与 2 条新 selftest 断言（总数 34）；`VERSION` 0.3.64。
- `docs/verification/b198.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 上面第 6 条列的全部原始输出；
  - `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 6 次。前 10 分钟先建 `docs/verification/b198.md` 骨架，第 8 次 Bash 之前必须改过 `tools/sync.cpp`。

**第 10 分钟前先建 `docs/verification/b198.md` 骨架**（节标题 + 口径写满），
再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
