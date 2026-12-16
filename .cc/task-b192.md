# 任务：huixin-sync diff——拉取前先预览（task-b192，Closes #950）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync` 已有 `code` / `pack` / `bundle` / `pull` / `unbundle`，但拿到配对码后只能直接 `pull` / `unbundle` 落盘，不能先看「这一包会加多少条、改多少条、哪些本地已经有了」。本单加只读子命令 `diff`：验码后把导出文件与本地数据根逐段对比，打印一行计数，不碰盘。

## 已核实事实

均在 `origin/main 1fb8bd3`（`VERSION=0.3.57`，`./build/huixin-sync --version` 输出 `huixin-sync 0.3.57`）上确认：

- `tools/sync.cpp` 共 1330 行。常量：`:33` `kExitOk=0`、`:34-35` `kExitFail=1` / `kExitUsage=2`、`:36` `kExitMismatch=3`；`:39` `kWeightsHeader = "# huixin-weights v1"`、`:41` `kBundleHeader = "# huixin-bundle v1"`、`:42-44` 段名 `## weights` / `## userdict` / `## typos`。
- `:46` `usage()`，现有子命令行顺序为 `--version`、`--selftest`、`code`、`pack`、`bundle`、`pull`、`unbundle`、`--data-dir`，末行退出码 `退出码: 0 成功，1 读写失败，2 用法错误或头行不对，3 配对码不匹配`。
- `:195` `loadExport(file, raw, body, reason, {headers})` 返回 `LoadStatus::{Ok,IoError,BadHeader}`；`:250` `PackageDigest digestOf(raw)`；`:276` `isSixDigits`；`:309` `resolveRoot(dataDir, hasDataDir, err)`（空根打 `找不到数据目录：给 --data-dir`）；`:320` `importWeights(root, body, stats, err)`（会写盘，diff 不许用它）；`:335` `runPull`；`:460` `readOptionalFile`；`:606` `parseBundleBody(body)` 把正文切成 `weights` / `userdict` / `typos` 三段（首个段名前的行忽略、空行忽略）；`:640` `appendUniqueLines(path, segment, added, err)`（整行去重，跳过空行与 `#` 开头行）；`:696` `runUnbundle`；`:752` `Harness`；`:800` `snapshotRoot(root)` 返回 `map<相对路径, 文件内容>`；`:823` `selftest()` 现 11 条断言、末行 `total=11 pass=11 fail=0`；`:1141` `main()` 按 `command` 分派，`bundle` / `pull` / `unbundle` 各自循环解析 `--code` / `--data-dir` 的空格与等号两种写法。
- `runPull` 的落盘调用顺序（`:345-366`）：`isSixDigits` → `loadExport` → `digestOf` 比 `digest.code` → `resolveRoot` → `importWeights`；`runUnbundle`（`:702-741`）同序，再把 userdict / typos 两段追加到 `<root>/userdict.txt`、`<root>/learning/typos.tsv`。
- 权重行格式见 `src/core/global_learner.cpp:1576` `parseRowLocked`：tab 分隔 8 列或 9 列，依次 `pattern / target / w / nEff / sessions / first / last / source / [picks]`；`w <= 0`、列数不对、数字解析失败都是坏行；`source == "suppress"` 的行进抑制表，`w < 0.01`（`GlobalLearner::kSuppressFloor`）直接跳过（不算坏行）。`:464` `load()` 同键合并：正向与抑制分表，同键 `w / nEff / sessions / picks` 取大。
- 只读查询入口（`src/core/global_learner.h`）：`:68` `struct LearnedRecord { pattern,target,w,nEff,sessions,first,last,source }`、`:187` `find(pattern,target)`、`:191` `listEntries()`、`:194` `listSuppressions()`。构造函数配 `LearnConfig{dir=root, enabled=true}` 时只读权重表；根不存在时会 `enabled()==false`（示例见 `importWeights` `:323-328`）。
- 本机实测：`./build/huixin-sync --selftest` 末行 `total=11 pass=11 fail=0`；`bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- CI `version-bump` 只对 `src/`、`data/`、`assets/icons/png/`、`CMakeLists.txt` 强制要求 VERSION 变化；`tools/` 不必，但本仓库惯例每个进 main 的 PR 仍把第三位 +1（`0.3.57` → `0.3.58`）。
- CI `lint` 的 docs 路径脱敏只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`；验收文档里临时路径写 `/tmp/...` 或脱敏成 `~/...`。
- `scripts/check-cli-selftest.sh` 只校验 9 个工具的 `--version` 形状、`--selftest` 末行与 `--help` 首行 `用法: `，不数子命令，本单不需要改它。

## 要做

1. `usage()` 加一行（放在 `unbundle` 之后）：
   `  diff <导出文件> --code <6位> [--data-dir <根>]`
   下一行说明 `                             验配对码后预览会新增/变化多少条，只读不写盘`；退出码行不动。
2. 新增 `int runDiff(file, code, dataDir, hasDataDir, out, err)`（放 `runUnbundle` 之后），并在 `main()` 加 `command == "diff"` 分支，参数解析与 `runUnbundle` 分支逐字同款（`--code` / `--data-dir` 的空格与等号两种写法、缺值退 2、多个位置参数退 2、未知开关退 2）。
   - 流程：`isSixDigits(code)` → `loadExport(file, raw, body, reason, {kWeightsHeader, kBundleHeader})` → `digestOf(raw)` 比 `digest.code`（不等打 `配对码不匹配` 退 3）→ `resolveRoot` → 算计数 → 打一行。
   - 头行是权重导出（`# huixin-weights v1`）时只算权重段；头行是整份包时用 `parseBundleBody` 取三段。
   - **绝不调用** `importWeights`、`appendUniqueLines`、`writeFileAtomic`，不 `create_directories`，不建 `.tmp`。
3. 计数口径（与 `GlobalLearner::load` 一致，逐条写进验收文档）：
   - 权重正文逐行扫：空行与 `#` 开头行跳过；按 `parseRowLocked` 同口径解析（8/9 列、`w > 0`、`nEff`/`sessions`/`picks` 为无符号整数、`pattern`/`target` 非空），不合规计 `weights_bad`；`source == "suppress"` 且 `w < 0.01` 的行跳过、不计任何字段。
   - 本地表：`LearnConfig{dir=root, enabled=true}` 建 `GlobalLearner`；`enabled()==false`（根不存在/打不开）时本地表按空算，**不报错**。抑制行只与 `listSuppressions()` 比，其余只与 `listEntries()` 比（两表同键互不影响）。
   - 同键不在本地表 → `weights_added` +1；同键已在 → 若传入行的 `w` / `nEff` / `sessions` / `picks` 任一**大于**本地记录对应字段计 `weights_changed` +1，否则 `weights_same` +1（`first`/`last` 时间差不单独计变化；`pattern` 比较前按 `parseRowLocked` 同款去键分隔符，简单做法是对 `pattern` 去掉 `'` 与 `’`）。
   - bundle 的 `userdict` / `typos` 段：非空且不以 `#` 开头的行为一条；目标文件（`<root>/userdict.txt`、`<root>/learning/typos.tsv`）不存在按空算；与目标文件已有整行或传入段内前面出现过的行重复的不计，其余分别计 `userdict_added` / `typos_added`。权重导出时这两项恒为 0。
   - 输出固定一行、字段顺序固定、tab 不做分隔（沿用现有 `key=value` 空格分隔）：
     `weights_added=<a> weights_changed=<c> weights_same=<s> weights_bad=<b> userdict_added=<u> typos_added=<t>`，末尾换行。
4. `selftest()` 追加至少 3 条断言（独立临时目录，沿用现有 `Harness` 写法，`snapshotRoot` 比前后）：
   - `diff 正码预测新增且零写入`：把 rootA 的 `pack` 导出对空的新目录 rootB 跑 `runDiff`，断言 `rc==0`、输出含 `weights_added=<与 pack 的 entries= 相同>` 且 `weights_changed=0`、`weights_bad=0`，`snapshotRoot(rootB)` 前后相同且 rootB 仍不存在（或仍为空）。
   - `diff 错码退 3 且零写入`：错码跑 `runDiff`，断言 `rc==kExitMismatch`、`err` 含 `配对码不匹配`、`out` 为空、root 快照不变。
   - `diff bundle 三段计数`：对 `bundle` 导出，先在已含同样数据的根上断言三项 added 全为 0、`weights_same>0`；再对新根断言 `userdict_added` / `typos_added` 等于导出段里的条目数且快照不变。
5. `VERSION` 写 `0.3.58`。
6. 新建 `docs/verification/b192.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 贴真实命令与原始输出：
   - `git diff origin/main --stat` 与 `git diff origin/main -- tools/sync.cpp`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b192.md`、`.cc/task-b192.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（末行 `total=<N> pass=<N> fail=0`，N ≥ 14，逐条列出原样的 PASS 行）；
   - `./build/huixin-sync --help` 前 20 行（含 `diff` 行）；
   - 用 `/tmp` 下两个目录做的真 CLI 演示：`pack` 出导出 → `diff` 对新根打印六个字段 → `ls -la` 证明新根里没有多出任何文件；再贴一行 `diff` 在同一根上重跑（应 added 变 0）；
   - 错码 `diff`：退出码 3、stderr 原文；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.58_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.58_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
   - `git diff --check` 无输出。
7. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.58`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、`CMakeLists.txt`、`scripts/`、其它 `tools/*.cpp`（只许改 `tools/sync.cpp`）。
- 不在 `diff` 路径里调用任何写盘函数；不建 socket、不调网络接口。
- 不改 `pull` / `unbundle` 现有输出字段与退出码；不改 `code` / `pack` / `bundle` 的输出。
- 不写任何 AI / 代理 / IDE 工具名；验收文档不出现 `/home/<用户>/...` 绝对路径。
- 不跑 `fcitx5` / `dpkg -i` / `apt` / `systemctl`，不改 `~/.config/fcitx5/`。
- 不把 `VERSION` 第二位改掉，不打 tag。

## 交付物

- `tools/sync.cpp` 的 `diff` 子命令（`runDiff` + `main` 分派 + `usage` 行）与 3 条以上新自检断言。
- `VERSION` = `0.3.58`。
- `docs/verification/b192.md`，五节齐全、§3 贴原始输出、§4 逐条结论、§5 写明未覆盖项（真机打字不在本单范围）。
- 全部自检、deb 校验、CLI 冒烟数字与上面「要做」第 6 条一致。

## 预算

最多 40 轮，构建最多 4 次。第 3 次 Bash 之前先建 `docs/verification/b192.md` 骨架（五节标题 + 口径写满），第 8 次工具调用之前必须已改过 `tools/sync.cpp`。先写 `runDiff` 与自检断言，再跑构建；构建与 `--deb` 各一次够用，不要反复重编。第 30 轮前 §3 的原始输出要贴齐，来不及就写清哪条没跑、原因是什么，不编数字。
