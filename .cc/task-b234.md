# 任务：b234——backups --detail 每份快照列三表文件数与总字节（task-b234，Closes #1079）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync backups` 只列 6 位快照码，看不到每份快照里实际有几份学习表、占多少字节；判断「哪份快照残缺」只能逐目录手 ls。本单给 `backups` 补 `--detail`（文本与 `--json` 都支持）：每份快照按码字典序列出 `files=<K> bytes=<B>`，JSON 在 `codes` 后追加 `items`。不带 `--detail` 时输出逐字节不变。

## 已核实事实

- `origin/main` = `c33ee93`（b233 已合，`VERSION=0.3.99`，`./build/huixin-sync --selftest` 为 `total=152 pass=152 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.100`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 156）。
- `tools/sync.cpp`（`origin/main` 行号；动手前按函数名/文案 grep 复核，合入后行号整体有位移）：
  - `usage()` 第 50 行；`backups` 用法行在第 67 行：`"  backups [--json] [--data-dir <根>]\n"`，说明在第 68 行。其它子命令行一律不动。
  - `struct SnapshotEntry` 在第 795 行：`{std::string code; std::filesystem::file_time_type time;}`。`collectSnapshots` 在第 2422 行（前向声明在第 801 行），只扫名字恰为 6 位数字的子目录，返回按修改时间降序、同时间码字典序升序。
  - `int runBackups(const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)` 在第 2568 行：`collectSnapshots(backupsDir)` → 把 code 收集后 `std::sort` 成字典序 → `json` 时输出 `{"backups":N,"latest":"<最新码或->","codes":[...]}`（键序固定），文本时逐行输出 code；无快照时 JSON 仍是 `{"backups":0,"latest":"-","codes":[]}`、文本零行。
  - 快照目录里三份学习表的相对文件名是 `weights.tsv`、`userdict.txt`、`typos.tsv`（见 `backupLearningTables` 第 372–374 行）；快照目录里可能还有别的无关文件，只数这三个普通文件（`std::filesystem::is_regular_file`），缺失计 0，字节数取 `std::filesystem::file_size`（`error_code` 重载，别抛异常）。
  - `main` 分派里 `backups` 的解析块从第 11252 行开始：只认 `--json`、`--data-dir <根>`、`--data-dir=<根>`，其余走 `usage(std::cerr); return kExitUsage;`。
  - `selftest()` 从第 3221 行开始；最后一条断言（编号 152，`unbundle --from-backup --backup --keep 文本与 JSON 裁剪`）在第 10969–11083 行附近，末尾 `std::filesystem::remove_all(work, ec);` 在第 11090 行。新断言追加在它之前（即 152 条之后、`remove_all` 之前）。可复用文件里的 `writeAll` 夹具写文件、`std::filesystem::create_directories`、`last_write_time`。
- 现有 `./build/huixin-sync backups --json` 在空根输出 `{"backups":0,"latest":"-","codes":[]}`；`./build/huixin-sync backups` 在空根零行。

## 要做

1. `usage()` 第 67–68 行：用法行改为 `  backups [--detail] [--json] [--data-dir <根>]\n`，说明行改为 `                             列出 learning/backups/ 下的快照配对码（字典序）；--detail 逐份列出快照内 weights.tsv / userdict.txt / typos.tsv 的存在份数与总字节；--json 输出单行 JSON\n`。其它子命令用法与说明不动。
2. `runBackups` 签名在 `bool json` 之后加 `bool detail = false`（放在 `out`/`err` 之前或照现有风格；既有调用点保持默认行为），`main` 的 `backups` 解析块认 `--detail` 并透传。不带 `--detail` 时走原分支，输出与现在逐字节相同。
3. `--detail` 文本：按现有 `codes` 的字典序逐行输出 `<码> files=<K> bytes=<B>`；`K` 只数该快照目录下 `weights.tsv`、`userdict.txt`、`typos.tsv` 三个普通文件（0–3），`B` 为三者 `file_size` 之和、缺失或取不到计 0；其它文件（如 `notes.txt`）与子目录不计。空根/无 `learning/backups/` 时零行输出、退 0。
4. `--detail` + `--json`：保留 `{"backups":N,"latest":"...","codes":[...]` 三个键与键序不变，在 `codes` 数组之后、右花括号前追加 `,"items":[{"code":"800001","files":3,"bytes":123},…]`，items 顺序与 `codes` 一致；空根输出 `{"backups":0,"latest":"-","codes":[],"items":[]}`。单个 item 的字段序固定为 `code`、`files`、`bytes`。
5. 未知参数（含 `--detail=1`）仍退 2、stdout 零字节；`--detail` 可与 `--json`、`--data-dir <根>`、`--data-dir=<根>` 任意组合、重复出现按开关幂等处理。
6. `--selftest` 在现读基数上 +4 条 PASS（148→…；现读 152 → 156），夹具放 `work` 下独立子目录，断言必须真增 4 条：
   ① 文本：造根下 `learning/backups/`，放两份快照目录 `800002`（三份表，内容已知字节数）与 `800001`（只有 `weights.tsv` + 一个无关文件 `notes.txt`）+ 一个非 6 位目录 `abcde1`；`runBackups(root, true, false, out, err, true)` 退 0、stderr 空，输出恰为两行 `800001 files=1 bytes=<w>\n800002 files=3 bytes=<w+u+t>\n`（码字典序升序，非 6 位不列，notes.txt 不计）；
   ② JSON：同夹具 `runBackups(..., json=true, detail=true)` 单行 JSON 含 `"backups":2,"latest":"800001","codes":["800001","800002"],"items":[{"code":"800001","files":1,"bytes":<w>},{"code":"800002","files":3,"bytes":<w+u+t>}]`；同夹具 `detail=false` 输出与改前格式逐字节相同且不含 `files`/`bytes`/`items` 字样；
   ③ 空根：`runBackups(emptyRoot, true, false, out, err, true)` 退 0 且 out 为空；`json=true, detail=true` 输出恰为 `{"backups":0,"latest":"-","codes":[],"items":[]}\n`；
   ④ 参数面（真 CLI 或等价断言）：`backups --detail=1` 退 2、stdout 零字节；`backups --detail --detail --json --data-dir=<根>` 退 0 且 JSON 含 `items`。既有 152 条断言全部保持 PASS。
7. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.99` → `0.3.100`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b234.md` 之外的文件；不改其它子命令的用法与行为；不改 `collectSnapshots` 的排序规则；不带 `--detail` 时输出与退出码逐字节不变。
- 不新增外部依赖（只用标准库与现有辅助函数）；`file_size`/`is_regular_file` 用 `error_code` 重载，不让异常冒出。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/sync.cpp` 的 `usage()` backups 两行、`runBackups` 的 `detail` 参数与 `--detail` 文本/JSON 输出、`main` 的 `backups` 解析块、4 条新 `--selftest` 断言（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（现为 `0.3.99` → `0.3.100`）。
- `docs/verification/b234.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b234.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `backups` 两行（含 `--detail` 说明）；
  - 真 CLI 演示（`mktemp -d` 造数据根，造两份快照：一份三表、一份单表+`notes.txt`，再加一个非 6 位目录）：`backups`（无 `--detail`，逐行只有码）、`backups --detail` 两行原文、`backups --json` 与 `backups --json --detail` 各一行原文；空根 `backups --detail`（零行、`wc -l` = 0）与 `backups --json --detail` 输出；`backups --detail=1` 的退出码与 `wc -c` stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 sync 的 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)` 与 `PASS huixin-sync --version (huixin-sync <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–7 与 #1079 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b234.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
