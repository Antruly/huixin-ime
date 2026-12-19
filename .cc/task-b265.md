# 任务：b265——huixin-settings --version --json：输出裸版本号单行 JSON（task-b265，Closes #1183）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-settings --version` 输出文本行 `huixin-settings 0.3.130`，`huixin-settings --version --json` 也仍是文本（`main()` 的 `--version` 预扫先于 `--json` 解析）。本单给 `huixin-settings` 补 `--version --json`：同一 argv 里同时有精确字面量 `--version` 与 `--json` 时输出单行 JSON `{"version":"0.3.131"}`（裸版本号，与 `cat VERSION` 相同），退 0；stderr 空、不建目录、不写盘。

## 已核实事实

- `origin/main` = `d60b92d`（b264 已合，`VERSION=0.3.130`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（应为 `0.3.130` → `0.3.131`）。
- `tools/settings.cpp` 第 5591 行 `usage()`：`"  --version          打版本号\n"`。
- `tools/settings.cpp` 第 5801–5810 行 `main()` 的 `--version` 预扫：`for (int i = 1; i < argc; ++i) { if (std::string(argv[i]) == "--version") { std::cout << "huixin-settings " << HUIXIN_VERSION << '\n'; return kExitOk; } }`。`HUIXIN_VERSION` 是 CMake 注入的编译期宏，不读盘。
- 当前行为（`origin/main` 构建产物）：`./build/huixin-settings --version` 与 `./build/huixin-settings --version --json` 都输出 `huixin-settings 0.3.130` 退 0；`./build/huixin-settings --version --json=1` 被预扫命中，输出 `huixin-settings 0.3.130` 退 0、stderr 空；`./build/huixin-settings --bogus --version` 输出 `huixin-settings 0.3.130` 退 0；`./build/huixin-settings --version=1` 走未知参数退 2、stdout 零字节、stderr 非空（4771 字节用法文本）。
- `./build/huixin-settings --selftest` 当前末行 `total=81 pass=81 fail=0`；`bash scripts/check-cli-selftest.sh` 当前末行 `total=36 pass=36 fail=0`；`bash scripts/check-deb.sh build/huixin-ime_<版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`（开工以实测为准）。
- `selftest()`（`tools/settings.cpp` 第 2285–5586 行）把 `HOME` 指到 `mkdtemp` 出的临时目录并 `unsetenv("XDG_CONFIG_HOME")`，结尾第 5583 行 `remove_all(home, ec)`；`harness.check` 现有 81 条。新增子进程断言可沿用 `std::filesystem::read_symlink("/proc/self/exe", ec)` 取自身路径（与 `tools/import.cpp` 的 `--version --json` 自检同口径），子进程里显式把 `XDG_CONFIG_HOME`/`XDG_DATA_HOME` 指向临时根下**尚不存在**的新路径（如 `home + "/ver-conf"`、`home + "/ver-data"`），跑完 `find <home> -mindepth 1 -maxdepth 1` 除原临时根外必须没有这两个新目录。

## 要做

1. `tools/settings.cpp` `main()` 的 `--version` 预扫（第 5803–5809 行）：遍历 argv 收集 `hasVersion` 与 `hasJson`（只认精确字面量 `--version` / `--json`，`--version=1`、`--json=1` 不算）；`hasVersion` 为真时，`hasJson` 打单行 `{"version":"<HUIXIN_VERSION>"}\n`，否则仍打 `huixin-settings <HUIXIN_VERSION>\n`，都退 0。
2. `--version` 仍优先于所有入口：`--version --json`、`--json --version`、`--version --json --quiet`、`--json learn list --version`、`--bogus --version` 都只打版本（前四个带 `--json` 的为 JSON 行，`--bogus --version` 为文本行）退 0，不跑子命令、不碰任何目录。
3. 精确字面量边界：`--version --json=1` 打文本 `huixin-settings <ver>` 退 0、stderr 空；`--version=1` 仍按未知参数退 2、stdout 零字节、stderr 非空；`--json` 各子命令口径与输出一字不变。
4. `tools/settings.cpp` `usage()`（第 5591 行）：`--version` 行改为 `--version          打版本号（配合 --json 输出单行 JSON {"version":"…"}）`。
5. `--selftest` 新增一条（放在 `std::filesystem::remove_all(home, ec);` 之前）：用 `/proc/self/exe` 起子进程，`XDG_CONFIG_HOME`/`XDG_DATA_HOME` 指向临时根下不存在的路径，跑 `--version`、`--version --json`、`--json --version`、`--version --json --quiet`、`--json learn list --version`、`--version --json=1`、`--version=1`，核对：带 `--json` 的四条 stdout 恰为 `{"version":"<HUIXIN_VERSION>"}` 单行、rc=0、stderr 空；`--version` 与 `--version --json=1` stdout 恰为 `huixin-settings <HUIXIN_VERSION>` 单行、rc=0、stderr 空；`--version=1` rc=2、stdout 零字节、stderr 非空；跑完 `XDG_CONFIG_HOME`/`XDG_DATA_HOME` 路径都不存在。selftest 总数应为 `total=82 pass=82 fail=0`。
6. `--selftest` 其余 81 条、`scripts/check-cli-selftest.sh`（36/36）、`scripts/check-deb.sh`（39/39）全部保持绿。
7. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；本轮 `0.3.130` → `0.3.131`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/settings.cpp`、`VERSION`、`docs/verification/b265.md` 之外的文件；不改 CMakeLists、其它工具。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b265.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/settings.cpp` 的 `--version --json` 预扫、帮助文案与新 selftest 断言；`VERSION` 第三位 +1（`0.3.131`）。
- `docs/verification/b265.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b265.md`、`tools/settings.cpp`）；
  - `cat VERSION` 与 `./build/huixin-settings --help` 全文（含更新后的 `--version` 行）；
  - 空临时 `XDG_CONFIG_HOME=<tmp>/conf`、`XDG_DATA_HOME=<tmp>/data`（都不存在）下，`./build/huixin-settings --version` 输出 `huixin-settings <新版本>` 退 0；`--version --json`、`--json --version`、`--version --json --quiet`、`--json learn list --version` 均只输出 `{"version":"<新版本>"}`、退 0、stderr 空，随后 `find <tmp> -mindepth 1 -print` 无输出；
  - `./build/huixin-settings --version --json=1` 输出文本 `huixin-settings <新版本>` 退 0；`./build/huixin-settings --version=1` 退 2、stdout 零字节、stderr 非空；
  - `./build/huixin-settings --selftest` 末行 `total=82 pass=82 fail=0`（并贴新增断言那一行 PASS）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–7。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b265.md` 骨架**（节标题 + 口径写满），再改 `tools/settings.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
