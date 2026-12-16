# 任务：huixin-settings learn doctor 加 `--json`（task-b163，Closes #860）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`learn list` / `learn stats` / `learn history` / `learn explain` / `phrase list` 都能 `--json`，
但 `huixin-settings learn doctor` 仍只打四段文本，`conflict=`/`truncated=`/`mixed=`/`bad=`
与明细行混在一起，脚本要按行切。本单给 `learn doctor` 补 `--json`，只改
`tools/settings.cpp` 与 `docs/verification/b163.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 2773568`（`VERSION=0.3.39`）上复现。

- `tools/settings.cpp:1286-1300` `DoctorRow` / `DoctorBucket`：`DoctorRow` 有
  `pattern`、`target`、`w`（`double`）、`source`、`suppressRow` 五个字段；
  `DoctorBucket` 有 `count` 与 `rows`（按 `w` 升序，然后 `pattern`、`target`）。
- `tools/settings.cpp:1302-1409` `int learnDoctor(const std::string &root, bool fix, long limit,
  std::ostream &out, std::ostream &err)`：只读体检，四档 `conflict` / `truncated` / `mixed` /
  `bad`；`:1372-1389` `printBucket` 打 `name=count` 后逐行
  `pattern\ttarget\tw(%.4f)\tsource`（受 `limit` 截断，默认 10）；`:1390` 打 `bad=`；
  `:1392-1407` 带 `fix` 时每档 `dropOne` 删权重最低那条并打 `fixed=<n>`。函数内不写盘（除非 fix）。
  别处调用：自检 `:2747` 起（`learnDoctor(root, false/true, 10, out, err)`，3 处）、
  `runLearn` `:1789`。加末尾默认参数 `bool json = false` 即可保持旧调用不变。
- `tools/settings.cpp:1756-1790` `runLearn` 的 `doctor` 分支：只认 `--fix`、`--limit N` /
  `--limit=N`，其它参数打 `未知参数: <arg>` + usage 退 2。现状实测（会红）：
  - `XDG_DATA_HOME=<夹具> ./build/huixin-settings learn doctor --json` 打
    `未知参数: --json` + 整份 usage 到 stderr、`rc=2`。
- 夹具格式：数据根 `<DIR>` 下 `learning/weights.tsv`，行格式见自检 `:2747-2775`
  （正向行 `pattern\ttarget\tw\tnEff\tsessions\tfirst\tlast\tsource\tn`，
  抑制行同样 9 列、`source=suppress`、其中 `nEff=0`/`sessions=0`）。
- `tools/settings.cpp:855-871` `writeJsonString(std::string_view, std::ostream &out)`
  （`\"`、`\\` 转义，`<0x20` 转 `\u00XX`，UTF-8 原样）；`:874-912` `learnList` 的 `--json`
  是单行、末尾一个 `\n`、键序固定、权重用 `%.4f`（如 `0.9000`）。本单照同一风格。
- `tools/settings.cpp:3265-3310` `usage()`：`:3286` 行
  `  learn doctor [--fix] [--limit N]`；`:3299-3302` 已有四行 `learn doctor …` 说明。
  末尾还有 `phrase list --json …` 一行（`:3306`）。
- 退出码 `:39-42`：`kExitOk=0`、`kExitFail=1`、`kExitUsage=2`。
- 自检 `selftest()` 第 47 项 `:3235-3257`（`短语 list --json`），
  `:3259` `remove_all(home, ec)`，摘要打印在 `:3260-3262`；新断言加在第 47 项之后、
  `remove_all` 之前，作为第 48 项。
- 本机 `jq` 在 `/usr/bin/jq`。

## 要做

1. `tools/settings.cpp`：`learnDoctor` 增末尾参数 `bool json = false`（默认值，旧调用不变）。
   `runLearn` 的 `doctor` 分支自己解析 `--json`：
   - `--json` 置位（布尔、无值、可重复、可出现在任意位置，不消耗下一个参数）；
   - `--fix`、`--limit N` / `--limit=N` 行为不变，其它以 `--` 开头的参数仍打
     `未知参数: <arg>` + usage 退 2。
2. 带 `--json` 时 stdout 打**单行** JSON（末尾一个 `\n`，不缩进），键序固定：
   `{"conflict":N,"truncated":N,"mixed":N,"bad":N,"rows":[{"bucket":"conflict","pattern":"…","target":"…","w":0.4800,"source":"select"},…],"fixed":M}`
   - `rows` 顺序与文本模式一致：先 `conflict`、再 `truncated`、再 `mixed`，每档内按现有
     `sortRows` 顺序，每档最多 `limit` 条（与文本模式同一截断口径，默认 10）；
   - `bucket` 取值 `conflict` / `truncated` / `mixed`；`w` 用 `%.4f`；
   - `conflict` / `truncated` / `mixed` 是各档 `count`（不受 `limit` 影响），`bad` 是
     `learner.badLineCount()`；
   - `fixed` 始终出现：不带 `--fix` 时为 `0`；带 `--fix` 时为本次实际删掉的条数
     （此时 `rows` 仍是删之前的体检结果，与文本模式打印顺序一致）；
   - 字符串走 `writeJsonString`；读失败（`learner.enabled()` 为假）的 stderr 与退出码 1
     与文本模式相同，stdout 为空；
   - 不带 `--fix` 时只读：`weights.tsv` 等文件字节不变。
3. 不带 `--json` 时文本输出一字节不变；`--fix` / `--limit` 的文本行为不变。
4. `usage()`：`:3286` 改 `  learn doctor [--fix] [--limit N] [--json]`，说明区加一行
   `learn doctor --json 输出单行 JSON，含 conflict、truncated、mixed、bad 计数，rows（bucket、pattern、target、w、source）与 fixed；`。
5. 自检加第 48 项：用与第 40 项相同的夹具（或等价新夹具），直接调
   `learnDoctor(root, false, 10, out, err, true)`（或经 `runLearn`），断言 JSON 逐字节等于期望
   （`conflict=1`/`truncated=1`/`mixed=1`/`bad=1`、三行 `rows`、`fixed=0`）、文本模式输出不变、
   调用前后文件字节相同；再断言 `--fix` 的 JSON 里 `fixed=3`。
6. 只改 `tools/settings.cpp` 与 `docs/verification/b163.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `learnDoctor` 文本输出任何字节；不改四档判定规则与 `dropOne` 删除语义；
  不改退出码语义；不影响 `learn list/stats/history/explain`。
- 不为了测试写 `~/.config/huixin`、`~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；
  夹具与输出只落 `build/` 下（跑 CLI 用 `XDG_DATA_HOME=build/<夹具>`，数据根是
  `<XDG_DATA_HOME>/huixin`）；不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （命令用 `$HOME` 或 `build/` 相对路径，输出里家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」）。

## 交付物

- `tools/settings.cpp` 的改动。
- `docs/verification/b163.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-settings build/huixin-settings-before`），贴
    `XDG_DATA_HOME=build/b163-root ./build/huixin-settings-before learn doctor --json`
    的 `未知参数` 原行与 `rc=2`；
  - 夹具造法（`build/b163-root/huixin/learning/weights.tsv`，复用第 40 项那 13 行）与
    改前文本输出原样；
  - 改后文本输出与改前逐字节相同（`cmp` 结论），改后 `--json` 原始单行、`jq -e .` 解析通过，
    `conflict`/`truncated`/`mixed`/`bad`/`rows`/`fixed` 与文本行逐项对照；两模式 `rc=0`；
    命令前后 `sha256sum` 相等；
  - `--fix --json` 一条（`fixed=3`），随后无 `--json` 的 `learn doctor` 确认四档归零；
  - `--json` 在 `doctor` 子命令参数前、后各一条；重复 `--json` 一条；
    `learn doctor --bad` 一条（stderr 原行 + `rc=2`）；`--limit 1 --json` 一条（每档至多 1 行 `rows`，
    计数仍是全量）；
  - `usage()` 的 `learn doctor` 行与新说明行；
  - `./build/huixin-settings --selftest` 末尾 `total=… pass=… fail=0` 行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b163.md` 骨架，第 8 次 Bash 之前改过
`tools/settings.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b163.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
