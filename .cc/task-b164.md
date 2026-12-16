# 任务：huixin-settings learn prune 加 `--json`（task-b164，Closes #863）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`learn list` / `stats` / `history` / `explain` / `doctor` 与 `phrase list` 都能 `--json`，
但 `huixin-settings learn prune` 仍只打 `floor=…\tbelow=…\tentries=…\tkept=…` 一行、
最多 5 条 `D\tpattern\ttarget\tw\tlast` 明细与 `removed=`，脚本要按行切。本单给
`learn prune` 补 `--json`，只改 `tools/settings.cpp` 与 `docs/verification/b164.md`，
不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 22e5efa`（`VERSION=0.3.39`）上复现。

- `tools/settings.cpp:1467-1494` `int learnPrune(const std::string &root, double floor,
  bool confirmed, std::ostream &out, std::ostream &err)`：先构造 `GlobalLearner`，
  `!learner.enabled()` 时 `err << "学习数据打不开: " << root`、返回 `kExitFail`；
  `entries = listEntries().size()`、`below = belowFloor(floor)`、`kept = entries - below.size()`；
  打 `floor=%.4f\tbelow=…\tentries=…\tkept=…\n`；再打前 `min(below.size(), 5)` 条
  `D\tpattern\ttarget\t%.4f(w)\tlast\n`；`confirmed ? pruneBelow(floor) : 0`
  得到 `removed`；最后打 `removed=…\n`，返回 `kExitOk`。读失败与干跑不写盘。
  调用处：自检 `:3023`（dry）、`:3034`（yes）、`:3049`（again）与 `runLearn` `:1808`。
  加末尾默认参数 `bool json = false` 即可保持旧调用不变。
- `src/core/global_learner.h:68-77` `LearnedRecord` 字段：`pattern`、`target`、`w`
  （`double`）、`nEff`、`sessions`、`first`、`last`、`source`；
  `src/core/global_learner.cpp:1202-1244` `belowFloor(double floor)` 跳过 `w<=0`、
  按当前时间衰减后过滤 `w < floor`，排序按 `w` 升序、再 `pattern`、再 `target`。
  `src/core/global_learner.h:36` 默认 `halfLifeDays = 30.0`，`:234` `kSuppressFloor = 0.01`。
- `tools/settings.cpp:1763-1808` `runLearn` 的 `prune` 分支：只认 `--yes`、
  `--floor N` / `--floor=N`，`seen > 2` 上限两个选项；地板只认 `(0, 1]`，越界打
  `--floor 只认 (0, 1]: <v>` 退 2；其它参数打 `未知参数: <arg>` + usage 退 2。现状实测（会红）：
  - `XDG_DATA_HOME=<夹具> ./build/huixin-settings learn prune --json` 打
    `未知参数: --json` + 整份 usage 到 stderr、`rc=2`。
- 夹具格式：数据根 `<DIR>` 下 `learning/weights.tsv`，9 列
  `pattern\ttarget\tw\tnEff\tsessions\tfirst\tlast\tsource\tn`；自检第 43 项
  `:3008-3058` 用 2 行夹具：`pian\t片\t0.5000…`（近期）与 `pian\t便\t0.0005…`（400 天前），
  干跑 `floor=0.0100\tbelow=1\tentries=2\tkept=1`，`--yes` 后 `removed=1` 只剩 `pian/片`，
  再跑 `below=0`、`removed=0`。
- `tools/settings.cpp:855-871` `writeJsonString(std::string_view, std::ostream &out)`
  （`\"`、`\\` 转义，`<0x20` 转 `\u00XX`，UTF-8 原样）；`learnStats` `:1498` 起、
  `--json` 分支 `:1547`，`learnDoctor` 的 `--json` 是单行、末尾一个 `\n`、键序固定、
  权重用 `%.4f`。本单照同一风格。
- `tools/settings.cpp:3428` `usage()` 行 `  learn prune [--yes] [--floor F]（默认干跑，--yes 才删）`；
  `:3443` 是 `learn doctor --json …` 说明行，新说明加在其后。
- 退出码 `:39-42`：`kExitOk=0`、`kExitFail=1`、`kExitUsage=2`。
- 自检第 48 项 `:3318-3397`（`learn doctor --json`），`:3399` `remove_all(home, ec)`，
  摘要打印在 `:3400-3402`；新断言加在第 48 项之后、`remove_all` 之前，作为第 49 项。
- 本机 `jq` 在 `/usr/bin/jq`。

## 要做

1. `tools/settings.cpp`：`learnPrune` 增末尾参数 `bool json = false`（默认值，旧调用不变）。
   `runLearn` 的 `prune` 分支自己解析 `--json`：
   - `--json` 置位（布尔、无值、可重复、可出现在任意位置，不消耗下一个参数，不计入
     `seen` 上限）；`--yes`、`--floor N` / `--floor=N` 行为与上限不变，其它以 `--` 开头的
     参数仍打 `未知参数: <arg>` + usage 退 2。
2. 带 `--json` 时 stdout 打**单行** JSON（末尾一个 `\n`，不缩进），键序固定：
   `{"floor":0.0100,"below":N,"entries":N,"kept":N,"rows":[{"pattern":"…","target":"…","w":0.5000,"last":"…"},…],"removed":M}`
   - `floor` 用 `%.4f`；`below` / `entries` / `kept` 与文本模式同值；
   - `rows` 与文本模式 `D` 行同口径：`belowFloor` 顺序的前至多 5 条，`w` 用 `%.4f`，
     `last` 原样（走 `writeJsonString`）；
   - `removed` 干跑为 `0`，带 `--yes` 为本次 `pruneBelow` 实际删除条数；`rows` 仍是删之前的预演；
   - 读失败（`learner.enabled()` 为假）的 stderr 与退出码 1 与文本模式相同，stdout 为空；
   - 不带 `--yes` 时只读：`weights.tsv` 等文件字节不变。
3. 不带 `--json` 时文本输出一字节不变；`--yes` / `--floor` 的文本行为不变。
4. `usage()`：`:3428` 改 `  learn prune [--yes] [--floor F] [--json]（默认干跑，--yes 才删）`，
   说明区加一行
   `learn prune --json 输出单行 JSON，含 floor、below、entries、kept，rows（pattern、target、w、last）与 removed；`。
5. 自检加第 49 项：用与第 43 项相同的两行夹具（或等价新夹具），直接调
   `learnPrune(root, 0.01, false, out, err, true)`，断言 rc=0、err 空、输出是单行且以
   `{"floor":0.0100,"below":1,"entries":2,"kept":1,"rows":[{"pattern":"pian","target":"便","w":`
   开头、含 `,"last":"`、以 `],"removed":0}\n` 结尾（全串只末尾一个换行）、
   `weights.tsv` 字节不变；断言文本模式输出不变（同第 43 项口径）；再断言
   `--yes` 的 JSON 以 `"removed":1}` 结尾且只剩 `pian/片`，第二次 `--yes` 的 JSON 里
   `"below":0` 且 `"removed":0`。
6. 只改 `tools/settings.cpp` 与 `docs/verification/b164.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `learnPrune` 文本输出任何字节；不改 `belowFloor` / `pruneBelow` 语义；不改退出码语义；
  不影响其它 `learn` 子命令。
- 不为了测试写 `~/.config/huixin`、`~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；
  夹具与输出只落 `build/` 下（跑 CLI 用 `XDG_DATA_HOME=build/<夹具>`，数据根是
  `<XDG_DATA_HOME>/huixin`）；不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （命令用 `$HOME` 或 `build/` 相对路径，输出里家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」）。

## 交付物

- `tools/settings.cpp` 的改动。
- `docs/verification/b164.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-settings build/huixin-settings-before`），贴
    `XDG_DATA_HOME=build/b164-root ./build/huixin-settings-before learn prune --json`
    的 `未知参数` 原行与 `rc=2`；
  - 夹具造法（`build/b164-root/huixin/learning/weights.tsv`，复用第 43 项那两行）与
    改前文本输出原样；
  - 改后文本输出与改前逐字节相同（`cmp` 结论），改后 `--json` 原始单行、`jq -e .` 解析通过，
    `floor`/`below`/`entries`/`kept`/`rows`/`removed` 与文本行逐项对照；两种模式 `rc=0`；
    干跑前后 `sha256sum` 相等；
  - `--yes --json` 一条（`removed=1`），随后无 `--json` 的 `learn prune` 确认 `below=0`、`removed=0`；
  - `--json` 在 `--floor 0.02 --yes` 之前、之后各一条；重复 `--json` 一条；
    `learn prune --bad` 一条（stderr 原行 + `rc=2`）；`--floor 0 --json` 一条（`rc=2`）；
  - `usage()` 的 `learn prune` 行与新说明行；
  - `./build/huixin-settings --selftest` 末尾 `total=… pass=… fail=0` 行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b164.md` 骨架，第 8 次 Bash 之前改过
`tools/settings.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b164.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
