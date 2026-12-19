# 任务：b268——huixin-probe --version --json：输出裸版本号单行 JSON（task-b268，Closes #1195）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-probe --version` 输出文本行 `huixin-probe <ver>`，`--version --json` 也仍是文本（`runCli()` 的 `--version` 预扫先于参数解析）。本单给 `huixin-probe` 补 `--version --json`：同一 argv 里同时有精确字面量 `--version` 与 `--json` 时输出单行 JSON `{"version":"<ver>"}`（裸版本号，与 `cat VERSION` 相同），退 0；stderr 空、不建目录、不写盘。`huixin-probe` 本身没有 `--json` 选项：不带 `--version` 的 `--json` 仍按未知参数退 2（现状不变）。

## 已核实事实

- 开工先 `cat VERSION` 现读，在其基础上第三位 +1；**不要照抄任何示例号**。
- `tools/probe.cpp` 第 441 行 `printUsage()`：`"  --version          打版本号\n"`。
- `tools/probe.cpp` 第 446–453 行 `runCli()` 的 `--version` 预扫：`for (int i = 1; i < argc; ++i) { if (std::string(argv[i]) == "--version") { out << "huixin-probe " << HUIXIN_VERSION << '\n'; return kExitOk; } }`。`HUIXIN_VERSION` 是 CMake 注入的编译期宏，不读盘。
- `runCliArgs()`（第 554 行起）把 `vector<string>` 转成 argv 后调 `runCli()`；`selftest()`（第 568 行起）里的 `run` lambda 就走它，所以新增断言可在进程内直接调 `run({...}, out, err)`。
- 当前行为（0.3.132 / 0.3.133 上 `probe.cpp` 未改，实测）：`--version`、`--version --json`、`--json --version`、`--version --json --quiet`、`--json nihao --version`、`--version --json=1`、`--bogus --version` 都输出文本 `huixin-probe <ver>` 退 0、stderr 空；`--version=1` 退 2、stdout 零字节、stderr 非空（usage）；单独 `--json` 同样退 2、stdout 零字节、stderr 非空。
- `./build/huixin-probe --selftest` 当前末行 `total=12 pass=12 fail=0`；`bash scripts/check-cli-selftest.sh` 当前末行 `total=36 pass=36 fail=0`（包含 huixin-probe，见脚本第 70 行）；`bash scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`（开工以实测为准）。
- `selftest()` 已把 `HOME`、`XDG_DATA_HOME`、`XDG_CONFIG_HOME` 指到临时根下的 `home`/`xdg-data`/`xdg-config`（第 591–596 行，均有 `saveEnv`/`restoreEnv`），第 735–739 行清理 `tempRoot` 并恢复环境变量。

## 要做

1. `tools/probe.cpp` `runCli()` 的 `--version` 预扫（第 448–453 行）：遍历 argv 收集 `hasVersion` 与 `hasJson`（只认精确字面量 `--version` / `--json`，`--version=1`、`--json=1` 不算）；`hasVersion` 为真时，`hasJson` 打单行 `{"version":"<HUIXIN_VERSION>"}\n`，否则仍打 `huixin-probe <HUIXIN_VERSION>\n`，都退 0。
2. `--version` 仍优先于所有入口：`--version --json`、`--json --version`、`--version --json --quiet`、`--json nihao --version` 只打版本 JSON 行、退 0、stderr 空；`--bogus --version` 打文本行、退 0；不跑查询、不读数据根、不碰任何目录。
3. 精确字面量边界：`--version --json=1` 仍打文本 `huixin-probe <ver>` 退 0、stderr 空；`--version=1` 仍按未知参数退 2、stdout 零字节、stderr 非空；不带 `--version` 的 `--json` 与 `--json=1` 仍退 2（现状不变）；既有 `--help` / `--keys` 等口径与输出一字不变。
4. `tools/probe.cpp` `printUsage()`（第 441 行）：`--version` 行改为 `--version          打版本号（配合 --json 输出单行 JSON {"version":"…"}）`。
5. `--selftest` 新增一条（放在第 736 行清理 `tempRoot` 之前，新增后总数 `total=13 pass=13 fail=0`）：用 `run()` 覆盖 7 种 argv——`--version`、`--version --json`、`--json --version`、`--version --json --quiet`、`--json nihao --version`、`--version --json=1`、`--version=1`，核对：带 `--json` 的四条 stdout 恰为 `{"version":"<HUIXIN_VERSION>"}` 单行、rc=0、stderr 空；`--version` 与 `--version --json=1` stdout 恰为 `huixin-probe <HUIXIN_VERSION>` 单行、rc=0、stderr 空；`--version=1` rc=2、stdout 零字节、stderr 非空。另在临时根下取尚不存在的 `tempRoot + "/ver-conf"`、`tempRoot + "/ver-data"` 临时设为 `XDG_CONFIG_HOME`/`XDG_DATA_HOME`（用现有 `saveEnv`/`restoreEnv` 保存恢复），再跑一次 `--version --json`，核对输出不变且这两个路径跑完都不存在（不建目录）。新增一条 `harness.check`。
6. `./build/huixin-probe --selftest` 13/13；`bash scripts/check-cli-selftest.sh` 保持 36/36；`bash scripts/check-deb.sh` 保持 39/39。
7. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1，不要写死）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/probe.cpp`、`VERSION`、`docs/verification/b268.md` 之外的文件；不改 CMakeLists、其它工具、`tools/replay.cpp`。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖；不新增 `--json` 作为 `huixin-probe` 的常规输出开关（本单只做 `--version` 组合）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b268.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/probe.cpp` 的 `--version --json` 预扫、`printUsage()` 帮助文案与新 selftest 断言；`VERSION` 第三位 +1。
- `docs/verification/b268.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b268.md`、`tools/probe.cpp`）；
  - `cat VERSION` 与 `./build/huixin-probe --help` 全文（含更新后的 `--version` 行）；
  - 空临时 `XDG_CONFIG_HOME=<tmp>/conf`、`XDG_DATA_HOME=<tmp>/data`（都不存在）下：`--version` 输出 `huixin-probe <新版本>` 退 0、stderr 空；`--version --json`、`--json --version`、`--version --json --quiet`、`--json nihao --version` 均只输出 `{"version":"<新版本>"}`、退 0、stderr 空，随后 `find <tmp> -mindepth 1 -print`（排除你自己的输出重定向文件）无新增目录；
  - `--version --json=1` 输出文本 `huixin-probe <新版本>` 退 0；`--version=1` 退 2、stdout 零字节、stderr 非空；单独 `--json` 退 2、stdout 零字节、stderr 非空；`--bogus --version` 输出文本行退 0；
  - `./build/huixin-probe --selftest` 末行 `total=13 pass=13 fail=0`（并贴新增断言那一行 PASS）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–7。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b268.md` 骨架**（节标题 + 口径写满），再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
