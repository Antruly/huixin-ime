# 任务：huixin-settings learn history 加 `--json`（task-b160，Closes #851）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-settings learn list --json`（b157）与 `learn stats --json`（b158）都已单行机器可读，
同属只读视图的 `learn history` 仍只打 `depth=N` 与 `#i pattern=… target=…` 文本行，
脚本得按空格和 `=` 切。本单给 `learn history` 补 `--json`，只改 `tools/settings.cpp`
与 `docs/verification/b160.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 2b838c0`（`VERSION=0.3.39`）上复现。

- `tools/settings.cpp:1016` `int learnHistory(const std::string &root, std::size_t limit,
  std::ostream &out, std::ostream &err)`；输出在 `:1026-1048`：
  第一行 `depth=<historySize()>`，随后对 `learner.undoHistory(limit)` 的每条打
  `#<i+1> pattern=<p> target=<t> existed=0|1 w=<%.4f> suppress=0|1 s_w=<%.4f>\n`。
- `tools/settings.cpp:1547-1579` `history` 分支：缺省 `limit=10`，参数循环只认
  `--limit`，其它任何参数（含 `--json`）走 `:1552-1555` `未知参数: <arg>` + usage 退 2；
  `--limit` 重复、缺值或不是 0..32 整数时在 `:1564-1574` 退 2。
- `tools/settings.cpp:1576` 调用 `learnHistory(root, static_cast<std::size_t>(limit),
  std::cout, std::cerr)`；别处唯一调用是自检 `:2959` `learnHistory(root, 1, out, err)`，
  加 `bool json = false` 默认值即可保持旧调用不变。
- `tools/settings.cpp:1418` `runLearn` 的 `--data-dir` / `--data-dir=` 预扫描在 `:1424-1449`，
  早于 `history` 分支，所以 `--data-dir` 与 `--json` 任意顺序都到得了这里。
- `tools/settings.cpp:829` 已有 `writeJsonString(std::string_view, std::ostream &out)`
  （`"`、`\` 转义，`<0x20` 转 `\u00XX`，UTF-8 原样）；`learn list --json` 实现 `:864-885`
  （单行、末尾一个 `\n`、键序固定），`learn stats --json` 在 `:1378-1405`，本单照同一风格。
- `tools/settings.cpp:3127` usage 行 `  learn history [--limit N]（看撤销栈，只读；第 1 条是下一次 undo 的对象）`；
  `:3138-3140` 附近说明区已有 `learn list --json` 与 `learn stats --json` 两行。
- 现状实测（会红）：空根 `build/b160-root`（`learning/` 空）下
  `./build/huixin-settings learn history --data-dir build/b160-root --json`
  打 `未知参数: --json` 与整份 usage，`rc=2`；不带 `--json` 打 `depth=0`，`rc=0`。
- 自检夹具样板见 `:2911-2970`（`learn-history` 用例：两次 `noteSelection` 后栈深 2，
  `#1 pattern=wm target=我们 existed=1 w=0.0800 suppress=0 s_w=0.0000`）。
- `undoHistory` 行字段来自 `huixin::UndoPreview`：`pattern` / `target` / `existed` /
  `w` / `hadSuppress` / `suppressW`（`src/core/global_learner.h:183`）。
- 本机 `jq` 在 `/usr/bin/jq`。

## 要做

1. `tools/settings.cpp`：`learnHistory` 增 `bool json = false`（默认值，旧调用不变）。
   `history` 分支参数循环认 `--json`（布尔，无值、不消耗下一个参数；与 `--limit N`
   任意顺序混用，多个 `--json` 接受；其它未知参数照旧报 `未知参数: <arg>` 退 2）。
2. 带 `--json` 时 stdout 打**单行** JSON（末尾一个 `\n`，不缩进），键序固定：
   `{"depth":N,"rows":[{"n":1,"pattern":"…","target":"…","existed":0,"w":0.0800,"suppress":0,"s_w":0.0000},…]}`。
   - `depth` = `learner.historySize()`；`rows` 顺序与文本 `#i` 行一致，最多 `limit` 条；
     `n` 从 1 起；`existed` / `suppress` 为 0|1；`w` / `s_w` 用 `%.4f` 作 JSON 数字；
     字符串转义复用 `writeJsonString`。
   - 栈空：`{"depth":0,"rows":[]}`；`--limit 0`：`{"depth":N,"rows":[]}`。
   - 仍然只读：不写盘，`weights.tsv` 与 `undo.tsv` 字节不变。
3. 不带 `--json` 时文本行一字节不变；`--limit` 越界 / 重复 / 缺值、未知参数、缺数据根
   的 stderr 与退出码照旧。
4. `usage()`：`learn history [--limit N]` 改 `learn history [--limit N] [--json]`，
   说明区加一行 `learn history --json 输出单行 JSON，含 depth、rows；` 一类说明。
5. 只改 `tools/settings.cpp` 与 `docs/verification/b160.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `learnHistory` 文本输出任何字节；不改 `--limit` 校验语义与退出码。
- 不为了测试写 `~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；夹具与输出只落 `build/` 下；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」，或只用 `build/` 相对路径）。

## 交付物

- `tools/settings.cpp` 的改动。
- `docs/verification/b160.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-settings build/huixin-settings-before`），贴
    `learn history --data-dir <夹具> --json` 的 `未知参数: --json` 与 `rc=2`；
  - 夹具造法（两层撤销栈，至少一条 `pattern`/`target` 含 `"` 与 `\`），改前/改后文本模式
    各一份原始输出 + `cmp` 结论；命令前后 `weights.tsv` / `undo.tsv` 的 `sha256sum` 相等；
  - `--json` 原始行、`jq .` 解析通过，`depth` / `n` / `existed` / `w` / `suppress` / `s_w`
    与文本行逐项对照；
  - 栈空与 `--limit 0` 各一条；`--json --limit 1` 与 `--limit 1 --json` 各一条；
    `--limit 33`、`--limit -1`、重复 `--limit`、未知参数各一条（stderr 原行 + `rc=2`）；
  - `usage()` 的 `learn history` 行与新说明行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b160.md` 骨架，第 8 次 Bash 之前改过
`tools/settings.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b160.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
