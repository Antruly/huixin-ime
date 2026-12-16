# 任务：huixin-settings learn stats 加 `--json`（task-b158，Closes #845）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-settings learn list`（b157）、`huixin-dict list`（b155）、`huixin-import`（b156）、
`huixin-learn-report`、`huixin-doctor` 都能打 `--json` 单行，`huixin-settings learn stats` 还是
`path=` / `entries=…` / `patterns=` / `top\t…` 文本行，脚本要自己按 `\t` 切。
本单给 `learn stats` 补 `--json`，只改 `tools/settings.cpp` 与 `docs/verification/b158.md`，
不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main f06a691`（`VERSION=0.3.39`）上复现。

- `tools/settings.cpp:1333` `int learnStats(const std::string &root, std::ostream &out, std::ostream &err)`；
  输出 `:1376-1389`：第一行 `path=<绝对路径>`，第二行
  `entries=<正向条数>\tmax=<config.maxEntries>\tsuppress=<抑制条数>\tbad=<badLineCount>`，
  第三行 `patterns=<串数>`，随后最多 5 行 `top\t<pattern>\t<count>\t<best %.4f>`；
  `ranked` 排序在 `:1368-1375`（count 降序、同数按 pattern 升序）；无 top 时不出 `top` 行。
- `tools/settings.cpp:1461-1467` `runLearn()` 的 `stats` 分支：`if (argc != 3) { usage(stderr); return kExitUsage; }`，
  `:1466` 调 `learnStats(root, std::cout, std::cerr)`；`--data-dir` / `--data-dir=` 已在 `:1396-1434` 先摘掉。
- `tools/settings.cpp:3095` usage 行 `  learn stats（只读总览）`；`:3109` 说明行
  `learn stats 给总条数、串数与前 5 个串，只读不写盘；`。
- `tools/settings.cpp:829` 已有 `writeJsonString(std::string_view, std::ostream &out)`（b157 加的，
  `"`、`\` 转义，`<0x20` 转 `\u00XX`，UTF-8 原样），`learn list --json` 直接用它；`learn stats --json` 复用同一个。
- `learnList` 的 JSON 实现 `:864-884`（单行、末尾一个 `\n`、键序固定），本单照同一风格。
- 自检里 `learnStats` 有两处 3 参调用：`:2756`（夹具根）与 `:2778`（空根），断言 `learn stats 总览与只读`
  （`:2783`）逐行比文本输出；加 `bool json = false` 默认值即可保持旧调用不变。
- 现状实测（会红）：夹具根 `build/b158-root`（`learning/weights.tsv`：4 条正向 + 1 条抑制 `guo 国 0.3000 … suppress 0`）
  下 `./build/huixin-settings learn stats --data-dir build/b158-root --json` 打整份 usage，`rc=2`。
- 文本基线（同一夹具）：
  `path=<夹具根>/learning/weights.tsv`、
  `entries=4\tmax=2000\tsuppress=1\tbad=0`、
  `patterns=3`、
  `top\tpian\t2\t0.5000`、`top\tchang\t1\t0.0700`、`top\tguo\t1\t0.0100`，`rc=0`。
  空夹具 `build/b158-empty`：`entries=0\tmax=2000\tsuppress=0\tbad=0`、`patterns=0`、无 `top` 行，`rc=0`。
- `--data-dir` 指向不存在的目录：stderr `数据目录不存在: <dir>`，`rc=1`（`runLearn` 里，`stats` 之前）。
- 本机 `jq` 在 `/usr/bin/jq`。

## 要做

1. `tools/settings.cpp`：`learnStats` 增 `bool json = false`（默认值，旧 3 参调用照旧），
   `stats` 分支参数循环认 `--json`（无值、不消耗下一个参数，与 `--data-dir` / `--data-dir=` 任意顺序混用），
   其它参数报 `未知参数: <arg>` + usage 退 2（与 `list` 分支同口径）。
2. 带 `--json` 时 stdout 打**单行** JSON（末尾一个 `\n`，不缩进），键序固定：
   `{"path":"…","entries":N,"max":N,"suppress":N,"bad":N,"patterns":N,"top":[{"pattern":"…","count":N,"best":N.NNNN},…]}`。
   - `path` 与文本第一行相同（绝对路径，拿不到用原串）；`entries` / `suppress` 为条数；
     `max` = `config.maxEntries`；`bad` = `learner.badLineCount()`；`patterns` = `ranked.size()`。
   - `top` 顺序与文本 `top` 行一致，最多 5 条；`count` 整数；`best` 用 `%.4f` 作 JSON 数字。
   - 字符串转义复用 `writeJsonString`。
   - 空数据根：`{"path":"…","entries":0,"max":2000,"suppress":0,"bad":0,"patterns":0,"top":[]}`。
3. 不带 `--json` 时文本行一字节不变；`数据目录不存在: <dir>` 退 1、`学习数据打不开: <root>` 退 1、未知参数退 2 照旧。
4. `usage()` 的 `learn stats（只读总览）` 改 `learn stats [--json]（只读总览）`，并在说明区加一行 `--json` 说明。
5. 只改 `tools/settings.cpp` 与 `docs/verification/b158.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `learnStats` 的文本输出、排序与 `listEntries()` / `listSuppressions()` 行为；不写盘。
- 不为了测试写 `~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；夹具与输出只落 `build/` 下；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」，或只用 `build/` 相对路径）。

## 交付物

- `tools/settings.cpp` 的改动。
- `docs/verification/b158.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-settings build/huixin-settings-before`），贴 `--json` 的整份
    usage（可只贴前 3 行 + 省略号）与 `rc=2`；
  - 文本模式改前/改后各一份原始行 + `cmp` 逐字节一致的结论（夹具根 + 空根）；
  - `--json` 单行原始输出，`jq .` 解析通过，`jq -r '"\(.path) \(.entries) \(.max) \(.suppress) \(.bad) \(.patterns)"'`
    + `jq -r '.top[] | "\(.pattern)/\(.count)/\(.best)"'` 与文本行逐项对照；空根（`top` 为 `[]`）一份；
  - `--data-dir` 与 `--json` 两种顺序各一条；未知参数（如 `--bogus`）的 `未知参数: --bogus` 与 `rc=2`；
  - `--help`/usage 里 `learn stats` 那一行与新说明行；
  - `./build/huixin-settings --selftest` 末尾汇总行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b158.md` 骨架，第 8 次 Bash 之前改过
`tools/settings.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b158.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
