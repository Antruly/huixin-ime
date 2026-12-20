# 任务：b286——huixin-panel 纳入 check-cli-selftest（task-b286，Closes #1251）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`scripts/check-cli-selftest.sh` 已覆盖 11 个用户态 CLI（`total=55`），`huixin-panel` 一直没进 `tools` 数组。panel 本身已经支持 `--version` / `--version --json` / `--selftest` / `--help` / 未知参数 rc=2，但 `--selftest` 没有标准汇总行、`--help` 没有「退出码: 」行，所以进不了这套统一冒烟。本单把这两处契约和工具表一起补齐。

## 已核实事实

- `origin/main` = `2af777e`（b285 任务单已合，代码 PR 在飞时按实际 main 现读），`cat VERSION` = `0.4.13`。开工先现读，第三位 +1（若 b285 已合则是 `0.4.14` → `0.4.15`）。
- `scripts/check-cli-selftest.sh`：
  - 第 2、8 行注释/usage 写「十一个」；
  - 第 62-74 行 `tools` 数组共 11 项：`huixin-settings`、`huixin-theme`、`huixin-dict`、`huixin-typos`、`huixin-import`、`huixin-learn-report`、`huixin-doctor`、`huixin-replay`、`huixin-probe`、`huixin-sync`、`huixin-phrases-gui`，缺 `huixin-panel`；
  - 每个工具 5 条断言（`--version`、`--version --json`、`--selftest`、`--help`、未知参数），当前 `bash scripts/check-cli-selftest.sh` 末行 `total=55 pass=55 fail=0`；
  - 第 133-135 行要求 `--selftest` 末个非空行匹配 `^total=([0-9]+) pass=([0-9]+) fail=0$`，且 `total >= 1`、`total == pass`；
  - 第 154-157 行要求 `--help` stdout 含 `^用法: ` 与 `退出码: `，stderr 为空；
  - 第 165-175 行要求未知参数 rc=2、stdout 空、stderr 非空。
- `tools/panel/panel.cpp` 第 862-909 行 `runSelftest()`：7 项检查（config、lock、dbus、map、click_hides、no_accept_focus、logo）全部通过才返回 0，输出一行 `selftest: config=ok lock=ok dbus=ok map=ok click_hides=0 no_accept_focus=1 logo=ok`，没有 `total=` 行。
- `tools/panel/main.cpp` 第 23-37 行 `usage()`：首行 `用法: huixin-panel [选项]`，有 `--version`、`--selftest`、`--json` 等说明，**没有 `退出码: ` 行**。
- 本机实测（`./scripts/build.sh` 产物，空 `XDG_DATA_HOME`/`XDG_CONFIG_HOME`）：`env -u DISPLAY build/huixin-panel --selftest` rc=0 打出上面那行；`build/huixin-panel --help` rc=0 无「退出码: 」；`--no-such-flag` rc=2、stdout 空、stderr 非空；`--version --json` 输出 `{"version":"<VERSION>"}`。

## 要做

1. `tools/panel/panel.cpp` 的 `runSelftest()`：保留现有 `selftest: …` 明细行，在其后再输出一行标准汇总 `total=7 pass=<P> fail=<F>`（7 项检查；全过时恰为 `total=7 pass=7 fail=0`，有一项失败则 `pass+fail=7` 且仍返回 1）。不改 7 项检查本身的逻辑与 stderr 失败文案。
2. `tools/panel/main.cpp` 的 `usage()`：补一行退出码说明，须含 `退出码:`（照其它工具的风格写清 0 全过、1 运行/检查失败、2 用法错误），保持 stdout 首行仍以 `用法: ` 开头。
3. `scripts/check-cli-selftest.sh`：第 62-74 行 `tools` 数组加 `huixin-panel`（共 12 项）；第 2、8 行的「十一个」改成「十二个」。
4. `VERSION` 第三位 +1（现读后 +1；若 b285 已合则是 `0.4.14` → `0.4.15`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只改 `tools/panel/panel.cpp`、`tools/panel/main.cpp`、`scripts/check-cli-selftest.sh`、`VERSION`、`docs/verification/b286.md`；不改 `src/`、`data/`、`CMakeLists.txt`、其它脚本。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`；panel 的 `--selftest` 不建窗，直接跑即可（不要跑会开窗的 `--show`/无参数）。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b286.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- panel 标准 selftest 汇总行、help 退出码行、`check-cli-selftest.sh` 12 项工具表与「十二个」文案、`VERSION` 第三位 +1。
- `docs/verification/b286.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b286.md`、`scripts/check-cli-selftest.sh`、`tools/panel/main.cpp`、`tools/panel/panel.cpp`）；
  - `cat VERSION`；
  - `env -u DISPLAY XDG_DATA_HOME=<tmp>/data XDG_CONFIG_HOME=<tmp>/config build/huixin-panel --selftest` 的完整输出与 `rc=`（末行 `total=7 pass=7 fail=0`）；
  - `build/huixin-panel --help` 的用法段与 `rc=`（含 `退出码:` 行）；
  - `build/huixin-panel --no-such-flag` 的 `rc=2`、stdout 字节数 0、stderr 非空；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=60 pass=60 fail=0` 与其中 `PASS huixin-panel --selftest (total=7 pass=7 fail=0)`、`PASS huixin-panel --help`、`PASS huixin-panel 未知参数 (rc=2)` 三行；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–4。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 10 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b286.md` 骨架**（节标题 + 口径写满），再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
