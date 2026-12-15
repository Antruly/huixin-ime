# 任务：huixin-settings learn list 加 `--json`（task-b157，Closes #842）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-dict list`（b155）、`huixin-import`（b156）、`huixin-learn-report`、`huixin-doctor` 都能打 `--json` 单行，
`huixin-settings learn list` 还是制表符表格 + `source=` / `total=` 两行脚注，脚本要按 `\t` 切。
本单给 `learn list` 补 `--json`，只改 `tools/settings.cpp` 与 `docs/verification/b157.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main b917c1d`（`VERSION=0.3.39`）上复现。

- `tools/settings.cpp:830` `int learnList(const std::string &root, long limit, std::ostream &out, std::ostream &err)`；
  表行格式 `:852-854`：`pattern \t target \t w(%.4f) \t nEff \t sessions \t source \n`，
  收尾 `:856-857`：`source=<loadSource()>`、`total=<rows.size()>`，恒返回 `kExitOk`。
- `tools/settings.cpp:1353` `runLearn()` 先把 `--data-dir` / `--data-dir=` 从参数里摘掉，再分派子命令；
  `list` 分支 `:1424-1455` 自己解析 `--limit` / `--limit=`（其余参数报 `未知参数: <arg>` + usage 退 2），
  `:1454` 调 `learnList(root, limit, std::cout, std::cerr)`。
- `tools/settings.cpp:3033` `usage()`，`:3046` 行是 `  learn list [--limit N]`。
- `tools/settings.cpp:2070-2098` 自检 17/18 断言 `learn list` 文本输出（空表 `source=none\ntotal=0\n`、两条按 w 降序）；
  `learnList` 另有 7 处自检调用（`:2114` `:2220` `:2284` `:2314` `:2617` `:2672` `:2704` `:2723`），都是 4 参调用，
  加参数必须给默认值或保持旧签名。
- `tools/dict.cpp:193` 已有 `writeJsonString(std::string_view, std::ostream&)`（`"`、`\` 转义，`<0x20` 转 `\u00XX`，UTF-8 原样），
  `learn list` 的 JSON 转义按同口径写一份（settings.cpp 里自己实现，别跨文件 include）。
- 现状实测（会红）：夹具根 `build/b157-root`（`learning/weights.tsv` 两条：`ni 你 0.3000 2 2 … retract`、`jian 见 0.0800 1 1 … select`）
  下 `./build/huixin-settings learn list --data-dir build/b157-root --json` 打 `未知参数: --json` + 整份 usage，`rc=2`。
- 文本基线（同一夹具）：`ni\t你\t0.3000\t2\t2\tretract`、`jian\t见\t0.0800\t1\t1\tselect`、`source=main`、`total=2`，`rc=0`；
  `--limit 1` 只出 `ni` 那条，脚注仍是 `source=main`、`total=2`。
- 空夹具（`build/b157-empty`）：`source=none`、`total=0`，`rc=0`。
- 转义夹具（target 含 `"` 与 `\`）：`ni → 你"好`、`ab → a\b` 能正常读入并按文本行原样打出。
- 本机 `jq` 在 `/usr/bin/jq`。

## 要做

1. `tools/settings.cpp`：`learnList` 增 `bool json = false`（默认值，旧 4 参调用照旧），`list` 分支参数循环认 `--json`
   （无值、不消耗下一个参数，与 `--limit` / `--limit=` / `--data-dir` 任意顺序混用；其它参数仍走 `未知参数:` 退 2）。
2. 带 `--json` 时 stdout 打**单行** JSON（末尾一个 `\n`，不缩进），键序固定：
   `{"entries":[{"pattern":"…","target":"…","w":N.NNNN,"nEff":N,"sessions":N,"source":"…"},…],"source":"…","total":N}`。
   - `w` 用 `%.4f` 输出为 JSON 数字；`nEff` / `sessions` 整数；`total` = `rows.size()`（不受 `--limit` 影响），
     `entries` 按 `--limit` 截断，顺序沿用 `listEntries()`（w 降序）。
   - 字符串转义同 `tools/dict.cpp:193` 口径；`source` 取 `learner.loadSource()`。
   - 空表：`{"entries":[],"source":"none","total":0}`。
3. 不带 `--json` 时文本行与 `source=` / `total=` 一字节不变；`学习数据打不开: <root>` 退 1、`--limit` 非法退 2 照旧。
4. `usage()` 的 `learn list [--limit N]` 改 `learn list [--limit N] [--json]`，并在说明区加一行 `--json` 说明。
5. 只改 `tools/settings.cpp` 与 `docs/verification/b157.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `learnList` 的文本输出、排序与 `listEntries()` / `loadSource()` 行为；不写盘。
- 不为了测试写 `~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；夹具与输出只落 `build/` 下；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」，或只用 `build/` 相对路径）。

## 交付物

- `tools/settings.cpp` 的改动。
- `docs/verification/b157.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-settings build/huixin-settings-before`），贴 `--json` 的
    `未知参数: --json` 与 `rc=2`（usage 全文可只贴前 3 行 + 省略号）；
  - 文本模式改前/改后各一份原始行 + `cmp` 逐字节一致的结论（两条夹具 + `--limit 1` + 空表）；
  - `--json` 单行原始输出，`jq .` 解析通过，`jq -r '.entries[] | "\(.pattern)/\(.target)/\(.w)/\(.nEff)/\(.sessions)/\(.source)"'`
    与文本行逐项对照；空表与 `--limit 1`（`entries` 1 条、`total` 仍 2）各一份；
  - 转义夹具的 `--json` 原始输出 + `jq -r '.entries[].target'` 取回的原串（含 `"` 与 `\`）；
  - `--data-dir` 与 `--json` 两种顺序各一条；`--help`/usage 里 `learn list` 那一行与新说明行；
  - `./build/huixin-settings --selftest` 末尾汇总行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b157.md` 骨架，第 8 次 Bash 之前改过
`tools/settings.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b157.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
