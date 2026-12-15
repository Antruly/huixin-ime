# 任务：huixin-replay 加 `--data-dir`，冻结数据根不用再借 `XDG_DATA_HOME`（task-b147，Closes #812）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

复核冻结口径时，`huixin-replay` 的 `--retype-audit` 与各 mode 里的 `PinyinCore` 只认
`platform::dataDir()`（`$XDG_DATA_HOME/huixin`），只能临时改环境变量；忘掉就退回真实学习根，
同一支交付能读出两种数。`--weights-dir` 又只管 `GlobalLearner` 与 ngram，两边口径对不上。
本单给 replay 加一个显式的数据根开关，只动 `tools/replay.cpp`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 4bc1e38`（`VERSION=0.3.39`）上复现。

- `tools/replay.cpp:467` 的 `Options` 没有数据根字段；`:495` 只有 `std::string weightsDir;`
  （`--weights-dir`，权重在 `<dir>/learning/weights.tsv`）。
- 解析在 `:3335-3340`（`--weights-dir` / `--weights-dir=`），未知参数报
  `未知参数: --data-dir` 并打 `printUsage()`（`:528-542`）退 2；现状实测：

  ```text
  $ ./build/huixin-replay --data-dir /tmp/nope
  未知参数: --data-dir
  用法: huixin-replay --log <path> ...
  ```

- replay 自己构造 `huixin::PinyinCore` 的地方共 4 处，都是无参默认构造（读
  `$XDG_DATA_HOME/huixin`）：
  - `runWideCost()` `:1067-1068`（签名只有 `events`，没有 `Options`）；
  - `runRetypeAudit()` `:1918-1922`（已有 `const Options *options`，可为空）；
  - `runBase()` `:2182-2185`；
  - `runSession()` `:2287-2290`。
- `src/core/pinyin_core.h:105-107`：`explicit PinyinCore(const std::string &dataRoot = {});`
  「dataRoot 非空时用它当数据根目录」；`pinyin_core.cpp:1446` / `:1468` 用它读
  `learning/ngram.tsv` 与 `learning/weights.tsv`（学习缩写），`:1368` 用它定
  `<dataRoot>/userdict.txt`。dataRoot 语义就是 `$XDG_DATA_HOME/huixin` 这一层。
- `runSession()` `:2303-2309` 的 `GlobalLearner` 只认 `options.weightsDir`；`:2364-2368`
  的 ngram 也只认 `options.weightsDir`。两条口径相互独立，本单不改。
- `--report-diff` 的参数互斥检查在 `:3460-3467`，`--wide-cost` 的互斥检查在 `:3478-3483`，
  `--weights-dir` 的目录校验在 `:3488-3495`（不存在报 `权重目录不存在: <dir>` 退 2）。
- 版本说明：本单只动 `tools/replay.cpp` 与 `docs/verification/b147.md`，不是
  `src/`/`data/`/`CMakeLists.txt`，按 `docs/VERSIONING.md` 不升 `VERSION`。

## 要做

1. `tools/replay.cpp` 的 `Options` 加 `std::string dataDir;`。
2. 参数解析（`:3335` 附近）加 `--data-dir <目录>` 与 `--data-dir=<目录>`：
   空值报用法错退 2；校验目录存在（照 `--weights-dir` 的 `exists` + `is_directory`，
   不存在报 `数据目录不存在: <dir>` 退 2）；`printUsage()` 的用法行补
   `[--data-dir <dir>]`。
3. 4 处 `PinyinCore` 构造改用数据根：
   - `runWideCost(const std::vector<Event> &events, const Options &options)`，
     调用点 `:3617` 传 `options`，构造 `huixin::PinyinCore core(options.dataDir);`；
   - `runRetypeAudit` 构造 `huixin::PinyinCore core(options ? options->dataDir : std::string());`；
   - `runBase` / `runSession` 构造 `huixin::PinyinCore core(options.dataDir);`。
4. 互斥：`--report-diff` 的参数检查里加入 `|| !options.dataDir.empty()`；
   `--report-diff-selftest` 同样拒绝（跟 `--report-diff` 走同一处分支即可）。
   `--wide-cost` 允许带 `--data-dir`（它本来就用 `PinyinCore`），不要把 `dataDir` 加进它的互斥列表。
5. 不改 `--weights-dir` 的语义与默认行为：不给 `--data-dir` 时四处都退回无参构造。
6. 只动 `tools/replay.cpp` 与 `docs/verification/b147.md`，项目里不出现任何代理/IDE 工具名。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*` 文件。
- 不改 `--weights-dir` 的读取路径与互斥规则，不改任何 mode 的统计口径、不改探针输出字段。
- 不为了测试碰 `~/.local/share/huixin`、`~/.config/fcitx5/` 或用户真实配置；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径（脱敏写 `~/…`）。

## 交付物

- `tools/replay.cpp` 的改动。
- `docs/verification/b147.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 冻结夹具构造（`build/` 下临时根：`learning/weights.tsv`、`learning/ngram.tsv`）与
    `XDG_DATA_HOME=<父目录> ./build/huixin-replay --log <日志> --weights-dir <根> --retype-audit | sha256sum`
    和 `./build/huixin-replay --log <日志> --data-dir <根> --weights-dir <根> --retype-audit | sha256sum`
    两组 `sha256sum` 原始输出，数值一致；
  - `--mode full --report <tsv>` 同样两组（各 `sha256sum` 报表文件 + stdout 末尾 `commits=` 行）；
  - 不给 `--data-dir` 时与改前二进制（或 `origin/main` worktree 编出的同命令）输出 `cmp` 一致；
  - `--data-dir ''`、`--data-dir /不存在` 的报错与 `rc`；`--report-diff` 带 `--data-dir` 的报错与 `rc`；
  - `./build/huixin-replay --help` 或用法行含 `--data-dir`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 3 次。**第 3 次 Bash 之前先建 `docs/verification/b147.md` 骨架**（节标题 + 口径写满），
**第 8 轮之前必须改过 `tools/replay.cpp`**。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
