# 任务：huixin-sync diff --list——逐条列出将新增与变化的条目（task-b193，Closes #953）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b192 的 `huixin-sync diff` 只印一行六个计数字段，用户看到「会加 12 条」后还想知道具体是哪几条。本单加只读开关 `--list`：不加时输出逐字节不变；加了就在计数行后按导出顺序逐条列出将新增/变化的权重行，以及将追加的用户词库与敲错表行，仍然不写盘。

## 已核实事实

均在 `origin/main 08ed1d7`（`VERSION=0.3.58`，`./build/huixin-sync --version` 输出 `huixin-sync 0.3.58`）上确认：

- `tools/sync.cpp` 共 1770 行。`usage()` 在 `:46`，其中 `diff` 行在 `:59`（`"  diff <导出文件> --code <6位> [--data-dir <根>]\n"`），说明行在 `:60`，退出码行在 `:62`。
- `runDiff(file, code, dataDir, hasDataDir, out, err)` 在 `:938`，到 `:1035` 结束。权重逐行循环在 `:985-1025`：`:990` `parseDiffWeightRow` 失败计 `weightsBad`；`:997-1001` 抑制行 `w < kSuppressFloor` 直接跳过；`:1002-1014` 查本地表，未命中 `++weightsAdded`、四字段任一变大 `++weightsChanged`、否则 `++weightsSame`。
- `countSegmentAdded(path, segment, added, err)` 在 `:911`，只计数不返回具体行；段内跳过空行与 `#` 开头行，与目标文件已有整行及段内前面出现过的行去重。
- 汇总输出在 `:1029-1034`，固定一行 `weights_added=… weights_changed=… weights_same=… weights_bad=… userdict_added=… typos_added=…\n`。
- `main()` 的 `diff` 分派在 `:1722-1767`，参数解析逐条照抄 `pull` / `unbundle`：`--code` / `--data-dir` 的空格与等号两种写法、缺值退 2、未知 `-` 开头退 2、多个位置参数退 2；`:1766` 调 `runDiff`。
- `selftest()` 现有 diff 断言：`:1420` 第 12 条「diff 正码预测新增且零写入」、`:1466` 第 13 条「diff 错码退 3 且零写入」、`:1491` 第 14 条「diff bundle 三段计数」，末行在 `:1528-1529` 打印 `total=<N> pass=<N> fail=<N>`。
- 夹具：`fixtureBody` 两条权重（`nihao\t你好\t0.3000…`、`shijie\t世界\t0.2000…`）+ 一条 `broken-line`；`bundleFile` / `bundleCode` 两段正文各 1 条（第 14 条断言里 `userdict_added=1 typos_added=1`）。
- 本机实测：`./build/huixin-sync --selftest` 末行 `total=14 pass=14 fail=0`；`bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- `tools/sync.cpp` 现有 `#include` 无 `<iomanip>`；数字格式化可用 `<cstdio>` 的 `snprintf("%.4f", …)` 或补 `<iomanip>`。
- `scripts/check-cli-selftest.sh` 只校验 9 个工具的 `--version` 形状、`--selftest` 末行与 `--help` 首行 `用法: `，不数子命令，本单不需要改它。
- CI `version-bump` 只对 `src/`、`data/`、`assets/icons/png/`、`CMakeLists.txt` 强制 VERSION 变化；`tools/` 不必，但本仓库惯例每个进 main 的 PR 仍把第三位 +1（`0.3.58` → `0.3.59`）。
- CI `lint` 的 docs 路径脱敏只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`；验收文档里临时路径写 `/tmp/...` 或脱敏成 `~/...`。

## 要做

1. `usage()`：`diff` 行加 `[--list]` 写成 `  diff <导出文件> --code <6位> [--data-dir <根>] [--list]`，说明行改为 `验配对码后预览会新增/变化多少条，只读不写盘；--list 逐条列出明细`（退出码行不动）。
2. `main()` 的 `diff` 分派新增 `else if (arg == "--list") { list = true; }`（放在 `--data-dir=` 分支之后、`arg[0] == '-'` 未知开关判定之前），并把 `list` 传给 `runDiff`（签名加一个 `bool list` 参数，放在 `hasDataDir` 之后；只此一处调用点）。
3. `runDiff`：
   - 权重循环里，`++weightsAdded` 且 `list` 为真时追加一条 `+weight <pattern> -> <target> w=<4位小数> <source>`；`iter != table.end()` 且判定为 changed 且 `list` 为真时追加一条 `~weight <pattern> -> <target> w=<4位小数> <source>`。`<pattern>` 用 `row.pattern`（已去分隔符）、`<target>` 用 `row.target`、`<source>` 用 `row.source`，`w` 四舍五入到小数点后 4 位（`snprintf("%.4f", row.w)`）。
   - `weightsBad` 行、抑制下限跳过的行、`weightsSame` 行一律不列。
   - 新增一个与 `countSegmentAdded` 同口径的只读辅助（可以给它加可选的 `std::vector<std::string> *outLines` 参数，或另写一个小函数），在 `countSegmentAdded` 的去重逻辑处把**新计入**的原始行收集起来；bundle 时分别收集 userdict 与 typos，`list` 为真时逐条打 `+userdict <原文行>` / `+typos <原文行>`（原文行原样输出，不 trim、不改 tab）。
   - 输出顺序固定：先打原样的六字段汇总行（不加 `--list` 时到此为止，逐字节与现在相同），再加 `list` 时依次打全部权重明细行（按导出文件顺序，新增与变化混排）、全部 `+userdict` 行、全部 `+typos` 行；每条一行、以 `\n` 结束。
   - 仍然**绝不调用** `importWeights`、`appendUniqueLines`、`writeFileAtomic`，不 `create_directories`，不建 `.tmp`。
4. `selftest()` 追加至少 3 条断言（沿用现有 `Harness` 与 `snapshotRoot` 写法，编号接在第 14 条后）：
   - `diff --list 明细与计数一致`：沿用第 12 条的 `diffPackFile` / `diffRoot`，先不带 `--list` 跑一次取 `plainOut`，再带 `--list` 跑一次取 `listOut`；断言 `listOut` 第一行恰等于 `plainOut` 全文，明细行含 `+weight nihao -> 你好 w=0.3000 select` 与 `+weight shijie -> 世界 w=0.2000 select`，`+weight` 行数等于 `weights_added`，`snapshotRoot(diffRoot)` 前后相同且根不存在。
   - `diff --list 错码无输出`：对第 13 条的 `wrongCode` 带 `--list` 跑，断言 `rc==kExitMismatch`、`out` 为空、`err` 含 `配对码不匹配`、`snapshotRoot(dataRoot)` 不变。
   - `diff --list bundle 两段明细`：对 `bundleFile` 在 `diffBundleRoot` 带 `--list` 跑，断言 `out` 含 `+userdict ` 与 `+typos ` 行各 1 条，且 `weights_added=2` 对应 2 条 `+weight` 行；再在已含同样数据的 `dataRoot` 带 `--list` 跑，断言只有汇总行、没有任何 `+` 开头的明细行（`out` 只有一行）；两次 `snapshotRoot` 都不变。
5. `VERSION` 写 `0.3.59`。
6. 新建 `docs/verification/b193.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b193.md`、`.cc/task-b193.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（末行 `total=<N> pass=<N> fail=0`，N ≥ 17，逐条列出原样的 PASS 行）；
   - `./build/huixin-sync --help` 前 16 行（含带 `[--list]` 的 `diff` 行）；
   - 真 CLI 演示：`/tmp` 下造一个小数据根 `pack` 出导出文件，对空根跑 `diff --code …`（贴原样计数行）与 `diff --code … --list`（贴计数行 + 明细行），`ls -la` 证明空根没有多出任何文件；再对已拉入的根重跑 `--list` 应只剩计数行；
   - 错码 `--list`：退出码 3、stdout 0 字节、stderr 原文；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.59_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.59_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
   - `git diff --check` 无输出。
7. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.59`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b193.md` 以外的文件。
- 不加网络调用，不写任何文件（`--list` 也必须零写入）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现 `/home/<用户>/.` 这类家目录点目录绝对路径。

## 交付物

- `tools/sync.cpp` 的 `--list` 实现与 `--selftest` 新断言；`VERSION` 0.3.59。
- `docs/verification/b193.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 上面第 6 条列的全部原始输出；
  - `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 45 轮，构建最多 6 次。前 10 分钟先建 `docs/verification/b193.md` 骨架，第 8 次 Bash 之前必须改过 `tools/sync.cpp`。

**第 10 分钟前先建 `docs/verification/b193.md` 骨架**（节标题 + 口径写满），
再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
