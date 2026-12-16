# 任务：huixin-settings learn explain 加 `--json`（task-b161，Closes #854）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`learn list`（b157）、`learn stats`（b158）、`learn history`（b160）都能 `--json`，
只剩只读的 `learn explain <缩写> [<词>]` 仍只有 P/S 制表符文本行，脚本要按列切。
本单给 `learn explain` 补 `--json`，只改 `tools/settings.cpp` 与 `docs/verification/b161.md`，
不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 311df00`（`VERSION=0.3.39`）上复现。

- `tools/settings.cpp:902-904` `int learnExplain(const std::string &root,
  const std::string &pattern, const std::string &target, std::ostream &out,
  std::ostream &err)`；别处调用 `:1709`（cli）、自检 `:2698` / `:2725` / `:2740`，
  加 `bool json = false` 默认值即可保持旧调用不变。
- 不带 target 分支 `:915-948`：先 `pattern=<原样串>` 一行，再
  `positive=<n>\tsuppress=<m>\ttruncated=yes|no`，随后每个正向行
  `P\ttarget\tw(nEff)\tsessions\tfirst\tlast\tsource`（`:937-939`），
  每个抑制行 `S\ttarget\tw\tfirst\tlast`（`:943-944`）；空结果返回 `kExitNotFound`(4)。
- 带 target 分支 `:949-969`：首行 `pattern=<串>\ttarget=<词>`，次行
  `positive=0|1\tw=…\tnEff=…\tsessions=…\tfirst=…\tlast=…\tsource=…`，
  末行 `suppress=…\tvisible=yes|no`；无记录且抑制 ≤0 返回 4（`:966-967`）。
- `tools/settings.cpp:1701-1710` `explain` 分支：只认 `argc == 4` 或 `5`，否则 usage 退 2；
  无任何选项解析。现状实测（会红）：
  - `./build/huixin-settings learn explain pian --data-dir build/b161-root --json`
    打 `pattern=pian\ttarget=--json` 与 `positive=0 … visible=no`，`rc=4`（把 `--json` 当词）；
  - `./build/huixin-settings learn explain --json --data-dir build/b161-root`
    打 `pattern=--json`，`rc=4`；
  - `./build/huixin-settings learn explain pian --data-dir build/b161-root`（空根）
    打 `pattern=pian`、`positive=0\tsuppress=0\ttruncated=no`，`rc=4`。
- `tools/settings.cpp:829` `writeJsonString(std::string_view, std::ostream &out)`
  （`"`、`\` 转义，`<0x20` 转 `\u00XX`，UTF-8 原样）；`learn list --json`、`learn stats --json`、
  `learn history --json` 都是单行、末尾一个 `\n`、键序固定，本单照同一风格。
- `tools/settings.cpp:1711` 起 `runLearn` 的 `--data-dir` / `--data-dir=` 预扫描早于 `explain` 分支，
  所以 `--data-dir` 与 `--json` 任意顺序都到得了这里。
- `tools/settings.cpp:3158` usage 行 `  learn explain <缩写> [<词>]（查不到时退出码 4）`；
  `:3167` 说明区已有 `learn explain 按串摊开正向与抑制两张表，给了词就只看这一对；`。
- 自检夹具与断言样板见 `:2676-2760`（第 41 项：正向 2、抑制 1，含 `first`/`last`/`source`）。
- 本机 `jq` 在 `/usr/bin/jq`。

## 要做

1. `tools/settings.cpp`：`learnExplain` 增 `bool json = false`（默认值，旧调用不变）。
   `explain` 分支自己解析参数：从 `argv[3]` 起遍历，
   - `--json` 置位（布尔、无值、可重复、可出现在任意位置，不消耗下一个参数）；
   - 以 `--` 开头的其它参数打 `未知参数: <arg>` + usage，退 2；
   - 其余当位置参数（最多 2 个，第 1 个是缩写、第 2 个是词）；
   - 位置参数 0 个或超过 2 个走 usage，退 2（与现状一致）。
2. 带 `--json` 时 stdout 打**单行** JSON（末尾一个 `\n`，不缩进），键序固定：
   - 不带词（按串）：
     `{"pattern":"…","positive":N,"suppress":M,"truncated":0,"pos":[{"target":"…","w":0.5000,"nEff":1,"sessions":1,"first":"…","last":"…","source":"…"}],"sup":[{"target":"…","w":0.3000,"first":"…","last":"…"}]}`
     - `truncated` 是 0|1（文本里的 yes/no 换成 1/0）；
     - `pos` 顺序与文本 `P` 行一致（`listEntries()` 原序），`sup` 与 `S` 行一致；
     - `pattern` 用传入原样串（不换成去分隔符的 key），与文本首行一致；
     - 字符串值全部走 `writeJsonString`；`w` 用 `%.4f` 作 JSON 数字，`nEff` / `sessions` 是整数。
   - 带词（按词）：
     `{"pattern":"…","target":"…","positive":0|1,"w":0.0000,"nEff":0,"sessions":0,"first":"-","last":"-","source":"-","suppress":0.0000,"visible":0|1}`
     - 无记录时 `w=0.0000`、`nEff=0`、`sessions=0`、`first`/`last`/`source` 都是 `"-"`，`visible=0`，与文本一致。
   - 退出码与文本模式完全相同（空结果 / 查不到仍返回 4）。
   - 仍然只读：不写盘，`weights.tsv` 字节不变。
3. 不带 `--json` 时文本输出一字节不变；缺参数、多余位置参数、未知参数、缺数据根的
   stderr 与退出码照旧（位置参数超 2 个仍走 usage 退 2）。
4. `usage()`：`learn explain <缩写> [<词>]` 改 `learn explain <缩写> [<词>] [--json]`，
   说明区加一行 `learn explain --json 输出单行 JSON，含 positive、pos、sup 或 target、visible；` 一类说明。
5. 只改 `tools/settings.cpp` 与 `docs/verification/b161.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `learnExplain` 文本输出任何字节；不改退出码语义（查不到仍 4）。
- 不为了测试写 `~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；夹具与输出只落 `build/` 下；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」，或只用 `build/` 相对路径）。

## 交付物

- `tools/settings.cpp` 的改动。
- `docs/verification/b161.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-settings build/huixin-settings-before`），贴
    `learn explain pian --data-dir <夹具> --json` 把 `--json` 当词的原始输出与 `rc=4`；
  - 夹具造法（一个串两条正向、一条抑制，正向里至少一个 `target` 含 `"` 与 `\`），
    改前/改后文本模式各一份原始输出 + `cmp` 结论；命令前后 `weights.tsv` 的 `sha256sum` 相等；
  - 按串 `--json` 原始行、`jq .` 解析通过，`pattern` / `positive` / `suppress` / `truncated` /
    `pos` / `sup` 与文本 `P` / `S` 行逐项对照；
  - 按词 `--json` 原始行（命中一条与查不到各一条），`positive` / `w` / `nEff` / `sessions` /
    `first` / `last` / `source` / `suppress` / `visible` 与文本逐项对照，退出码 0 与 4 各自留证；
  - 空根按串 `--json`（`{"pattern":…,"positive":0,"suppress":0,"truncated":0,"pos":[],"sup":[]}`，`rc=4`）；
  - `--json` 在缩写前、缩写后、词后各一条；重复 `--json` 一条；`--json --limit 3` 与
    `learn explain`（无参数）、`learn explain a b c` 各一条（stderr 原行 + `rc=2`）；
  - `usage()` 的 `learn explain` 行与新说明行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b161.md` 骨架，第 8 次 Bash 之前改过
`tools/settings.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b161.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
