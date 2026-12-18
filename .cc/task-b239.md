# 任务：b239——diff --quiet 配合 --list 只输出汇总（task-b239，Closes #1094）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync diff --list` 文本模式先打一行计数、再逐条列出明细行；`--list --json` 是单行 JSON 但末尾带 `items` 数组。脚本只想取汇总时还得截断或忽略明细。本单给 `diff` 补 `--quiet`：与 `--list` 同用时文本只保留首行计数、JSON 省略 `items` 数组；不带 `--list` 时输出逐字节不变。取 `--quiet` 只认精确字面量、可重复、顺序不限，与现有 `--json` / `--verify` / `--from-backup` / `--data-dir` 任意组合。

## 已核实事实

- `origin/main` = `d10df59`（b238 已合，`VERSION=0.3.104`，`./build/huixin-sync --selftest` 末行为 `total=172 pass=172 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.105`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 176）。
- `tools/sync.cpp`（`origin/main` 行号；动手前按函数名/文案 grep 复核，合入后行号整体有位移）：
  - `usage()` 里 `diff` 两行在第 63–64 行：第 63 行 `"  diff [<导出文件> --code <6位> | --from-backup <配对码>|latest] [--json] [--data-dir <根>] [--list] [--verify]\\n"`，第 64 行说明以「…--list 逐条列出明细；--json 输出单行 JSON；--list 与 --json 可同用：JSON 在六个计数键后追加 items 数组（逐条明细，顺序与文本 --list 一致）」结尾。其它子命令行一律不动。
  - `runDiffContent` 定义在第 2074–2208 行：`int runDiffContent(const std::string &root, bool bundle, const BundleSections &sections, const std::string &weightsBody, bool list, bool json, std::ostream &out, std::ostream &err)`。
    - JSON 分支第 2156–2190 行：先输出 `{"weights_added":…,"weights_changed":…,"weights_same":…,"weights_bad":…,"userdict_added":…,"typos_added":…`，`if (list)` 时追加 `,"items":[…]`（`weightLines` 的 `jsonItems` + `userdictLines` 的 `{"kind":"userdict","op":"add","line":…}` + `typosLines` 的 `{"kind":"typos","op":"add","line":…}`），末行 `}\n`。
    - 文本分支第 2192–2206 行：先输出一行 `weights_added=… weights_changed=… weights_same=… weights_bad=… userdict_added=… typos_added=…\n`，`if (list)` 时逐行输出 `weightLines`（元素不带换行，按 `out << line << '\n'` 输出）、`+userdict <行>`、`+typos <行>`。
  - `runDiff` 定义在第 2213–2253 行，签名 `int runDiff(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool list, bool json, std::ostream &out, std::ostream &err)`，末行 `return runDiffContent(root, bundle, sections, weightsBody, list, json, out, err);`（第 2252–2253 行）。
  - `runDiffFromBackup` 定义在第 2257–2335 行，签名 `int runDiffFromBackup(const std::string &backupCode, const std::string &dataDir, bool hasDataDir, bool list, bool json, bool verify, std::ostream &out, std::ostream &err)`，末行 `return runDiffContent(root, true, sections, sections.weights, list, json, out, err);`（第 2333–2334 行）。
  - `runDiffCommand` 定义在第 2338–2420 行：解析 `--code` / `--code=`、`--from-backup` / `--from-backup=`、`--data-dir` / `--data-dir=`、`--list`、`--json`、`--verify`，未知 `-` 开头参数走 `usage(err)` 退 2；末尾分别调 `runDiffFromBackup(..., list, json, verify, out, err)`（第 2409–2410 行）与 `runDiff(file, code, dataDir, haveDataDir, list, json, out, err)`（第 2420 行）。
  - 现有 `diff` 自检断言：15–17 在第 3871–3998 行附近（`diff --list 明细与计数一致` / `diff --list 错码无输出` / `diff --list bundle 两段明细`）；125–128 在第 9309–9469 行附近（`diff --list --json` 文件模式、`--from-backup --list --json`、空差异与错误分支、`--json/--list 旧口径输出逐字节不变`）。夹具写法参考第 9290–9350 行：`jfLocalWeights` / `jfWeightsSegment`、`jfUserdictSegment`、`jfTyposSegment`，`jfBundle` 与 `jfSnapDir`。
  - `selftest()` 最后一条断言（编号 172）在第 12315–12360 行，第 12361 行 `std::filesystem::remove_all(work, ec);`，第 12362 行打印 `total=`。新断言追加在 172 块之后、`remove_all` 之前。
- 现有 `./build/huixin-sync diff <包> --code <码> --list --quiet --data-dir <根>` 把 `--quiet` 当未知参数：`usage(std::cerr)` 退 2、stdout 零字节。
- 现有 `diff --list` 文本输出 = 首行计数 + 逐条明细；`diff --list --json` 单行 JSON 末带 `"items":[…]`；空差异 `--list --json` 带 `"items":[]`；不带 `--list` 时文本一行计数、`--json` 单行六键。

## 要做

1. `usage()` 第 63–64 行：用法行改为 `  diff [<导出文件> --code <6位> | --from-backup <配对码>|latest] [--json] [--data-dir <根>] [--list] [--quiet] [--verify]\\n`，说明末尾（`顺序与文本 --list 一致）` 之后）补「；--quiet 配合 --list：文本只保留计数行、JSON 省略 items 数组」；其它子命令用法与说明不动。
2. `runDiffContent` 签名在 `err` 之后加 `bool quiet = false`（既有调用点保持默认行为）。`quiet` 只抑制 `--list` 的明细部分：
   - JSON + `list` + `quiet`：输出单行 `{"weights_added":…,"weights_changed":…,"weights_same":…,"weights_bad":…,"userdict_added":…,"typos_added":…}\\n`，键序与不带 `quiet` 时一致，不带 `"items"` 键；
   - JSON + `quiet`（无 `list`）：与不带 `quiet` 逐字节一致（本就无 `items`）；
   - 文本 + `list` + `quiet`：只输出首行计数 `weights_added=… weights_changed=… weights_same=… weights_bad=… userdict_added=… typos_added=…\\n`，不输出明细行；
   - 文本 + `quiet`（无 `list`）：与不带 `quiet` 逐字节一致；
   - 不带 `quiet`：`--list` / `--json` / `--list --json` 输出逐字节不变。
3. `runDiff` 与 `runDiffFromBackup` 签名均在 `err` 之前或之后追加 `bool quiet = false`（保持既有调用点可编译、默认行为不变），并透传给 `runDiffContent`。`runDiffCommand` 解析 `--quiet`（只认精确字面量、可重复幂等、顺序不限），其它未知参数行为不变，透传 `quiet` 到两条路径。
4. `--selftest` 在现读基数上 +4 条（现为 172 → 176），夹具放 `work` 下独立子目录，断言必须真增 4 条 PASS：
   ① 文件模式 `--list --quiet` 文本：造含权重新增/变化/相同、userdict/typos 新增的包（可复用 125 夹具形状但独立目录），`runDiffCommand({bundle, "--code", code, "--list", "--quiet", "--data-dir", root}, …)` 退 0、stderr 空、输出恰为首行计数（与不带 `--quiet` 的 `--list` 的首行逐字节相同），且输出行数为 1（不含任何明细行）；
   ② `--list --json --quiet`：同夹具退 0、stderr 空、输出恰为六键 JSON 一行、不含 `"items"` 键，且与不带 `--quiet` 的 `--list --json` 去掉 `,"items":[…]` 后逐字节相同；空差异包下 `--list --json --quiet` 输出 `{"weights_added":0,"weights_changed":0,"weights_same":0,"weights_bad":0,"userdict_added":0,"typos_added":0}\\n`（不带 `--quiet` 仍带 `"items":[]`）；
   ③ `--from-backup latest --list --quiet --json` 与同快照等价包文件模式 `--list --quiet --json` 逐字节一致、只读（前后 `snapshotRoot` 相同），且 `--from-backup <码> --list --quiet` 文本与文件模式同首行；
   ④ 参数面与旧口径：`runDiffCommand({bundle, "--code", code, "--quiet=1"}, …)` 退 2、stdout 零字节、stderr 非空；`--quiet` 重复两次与单次输出相同；不带 `--list` 时 `--quiet` 文本与 `--json` 输出分别与不带 `--quiet` 逐字节相同；错码 `--list --quiet` 仍退 3、stdout 零字节、stderr `配对码不匹配\\n`；`--verify` 等既有错误分支行为不变。既有 172 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.104` → `0.3.105`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b239.md` 之外的文件；不改其它子命令用法与行为；不改不带 `--quiet` 时 `diff` 的任何输出（文本、JSON、`--list`、`--verify`、错误路径）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/sync.cpp` 的 `usage()` diff 两行、`runDiffContent` 的 `quiet` 参数与输出分支、`runDiff`/`runDiffFromBackup` 透传、`runDiffCommand` 的 `--quiet` 解析、4 条新 `--selftest` 断言（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（现为 `0.3.104` → `0.3.105`）。
- `docs/verification/b239.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b239.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `diff` 两行（含 `--quiet` 说明）；
  - 真 CLI 演示（`mktemp -d` 造含差异的 bundle 与数据根）：`diff <包> --code <码> --list` 原文（首行计数 + 明细行）；`diff … --list --quiet` 原文（仅一行）；`diff … --list --json` 与 `diff … --list --json --quiet` 各一行原文（后者无 `"items"`）；空差异包 `--list --json --quiet` 一行原文；`diff … --list --quiet --from-backup latest --data-dir <根>` 一行原文；`diff … --quiet=1` 的退出码与 `wc -c` stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 sync 的 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)` 与 `PASS huixin-sync --version (huixin-sync <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1094 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b239.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
