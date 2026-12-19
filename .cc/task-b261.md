# 任务：b261——huixin-sync --version --json：输出裸版本号单行 JSON（task-b261，Closes #1169）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync --version` 输出文本行 `huixin-sync 0.3.126`，`huixin-sync --version --json` 也仍是文本（`main()` 的 `--version` 预扫先于子命令解析，`--json` 只在各子命令里认）。本单给 `huixin-sync` 补 `--version --json`：同一 argv 里同时有精确字面量 `--version` 与 `--json` 时输出单行 JSON `{"version":"0.3.127"}`（裸版本号，与 `cat VERSION` 相同），退 0；stderr 空、不建目录、不写盘。

## 已核实事实

- `origin/main` = `b13455a`（b260 已合，`VERSION=0.3.126`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（应为 `0.3.126` → `0.3.127`）。
- `tools/sync.cpp` 第 50–53 行 `usage()` 开头：`"用法: huixin-sync <子命令> [参数]\n"`、`"  --version                  打版本号\n"`、`"  --selftest                 在临时目录里跑内置自检\n"`。没有全局 `--json` 行（`--json` 是各子命令自己的选项）。
- `tools/sync.cpp` 第 14292–14299 行 `main()` 的 `--version` 预扫：`for (int i = 1; i < argc; ++i) { if (std::string(argv[i]) == "--version") { std::cout << "huixin-sync " << HUIXIN_VERSION << '\n'; return kExitOk; } }`。`HUIXIN_VERSION` 是 CMake 注入的编译期宏，不读盘。
- 当前行为（`origin/main` 构建产物）：`./build/huixin-sync --version` 与 `./build/huixin-sync --version --json` 都输出 `huixin-sync 0.3.126` 退 0；`./build/huixin-sync --version=1` 走未知命令分支退 2、stdout 零字节。
- `./build/huixin-sync --selftest` 当前末行 `total=188 pass=188 fail=0`；`./scripts/check-cli-selftest.sh` 当前末行 `total=36 pass=36 fail=0`；`bash scripts/check-deb.sh build/huixin-ime_<版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`。
- 自检里起子进程的既有写法：`std::filesystem::read_symlink("/proc/self/exe", ec)` 取自身路径，再用 `std::system("'<exe>' <args> > '<out>' 2> '<err>'")` 拿 stdout/stderr/退出码（见 `tools/sync.cpp` 约 14091–14110 行 `exe` / `runCli`）。

## 要做

1. `tools/sync.cpp` `main()` 的 `--version` 预扫（第 14292–14299 行）：遍历 argv 收集 `has_version` 与 `has_json`（只认精确字面量 `--version` / `--json`，`--version=1`、`--json=1` 不算）；`has_version` 为真时，`has_json` 打单行 `{"version":"<HUIXIN_VERSION>"}\n`，否则仍打 `huixin-sync <HUIXIN_VERSION>\n`，都退 `kExitOk`。
2. `--version` 仍优先于所有入口：`--version --json`、`--json --version`、`--version --json --quiet`、`--json diff --version` 都只打版本 JSON 行退 0。
3. 精确字面量边界：`--version --json=1` 打文本 `huixin-sync <ver>` 退 0；`--version=1` 仍按未知命令退 2、stdout 零字节、stderr 非空；各子命令的 `--json` 行为与输出一字不变。
4. `usage()`（第 50–53 行）：`--version` 行改为 `--version                  打版本号（配合 --json 输出单行 JSON {"version":"…"}）`，并在其后补一行 `--json                     配合 --version 输出单行 JSON；各子命令的 --json 见下`（文案可微调，语义必须写到 `--version --json`）。
5. `--selftest` 新增第 189 条：用 `/proc/self/exe` 起子进程，在空临时目录（`XDG_CONFIG_HOME`/`XDG_DATA_HOME` 指向不存在路径）下跑 `--version`、`--version --json`、`--json --version`、`--version --json --quiet`、`--json diff --version`、`--version --json=1`、`--version=1`，核对：前四者中带 `--json` 的 stdout 恰为 `{"version":"<HUIXIN_VERSION>"}` 单行、`--version` 与 `--version --json=1` 恰为 `huixin-sync <HUIXIN_VERSION>` 单行，rc=0、stderr 空；`--version=1` rc=2、stdout 零字节、stderr 非空；跑完 `find <tmp> -mindepth 1 -print` 无输出。selftest 总数应为 `total=189 pass=189 fail=0`。
6. `--selftest` 其余 188 条、`scripts/check-cli-selftest.sh`（36/36）、`scripts/check-deb.sh`（39/39）全部保持绿。
7. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b261.md` 之外的文件；不改 CMakeLists、其它工具。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b261.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/sync.cpp` 的 `--version --json` 预扫、用法说明与 selftest 第 189 条；`VERSION` 第三位 +1。
- `docs/verification/b261.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b261.md`、`tools/sync.cpp`）；
  - `cat VERSION` 与 `./build/huixin-sync --help` 全文（含更新后的 `--version`/`--json` 行）；
  - 空临时 `XDG_CONFIG_HOME=<tmp>/conf`、`XDG_DATA_HOME=<tmp>/data`（都不存在）下，`./build/huixin-sync --version` 输出 `huixin-sync <新版本>` 退 0；`--version --json`、`--json --version`、`--version --json --quiet`、`--json diff --version` 均只输出 `{"version":"<新版本>"}`、退 0、stderr 空，随后 `find <tmp> -mindepth 1 -print` 无输出；
  - `./build/huixin-sync --version --json=1` 输出文本 `huixin-sync <新版本>` 退 0；`./build/huixin-sync --version=1` 退 2、stdout 零字节、stderr 非空；
  - `./build/huixin-sync --selftest` 末行 `total=189 pass=189 fail=0`（并贴新增断言那一行 PASS）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–7。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b261.md` 骨架**（节标题 + 口径写满），再改 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
