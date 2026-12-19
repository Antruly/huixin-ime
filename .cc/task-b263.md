# 任务：b263——huixin-doctor --version --json：输出裸版本号单行 JSON（task-b263，Closes #1177）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-doctor --version` 输出文本行 `huixin-doctor 0.3.128`，`huixin-doctor --version --json` 也仍是文本（`main()` 的 `--version` 预扫先于 `--json` 解析，`--json` 只在 `run()` 里认）。本单给 `huixin-doctor` 补 `--version --json`：同一 argv 里同时有精确字面量 `--version` 与 `--json` 时输出单行 JSON `{"version":"0.3.129"}`（裸版本号，与 `cat VERSION` 相同），退 0；stderr 空、不建目录、不写盘。

## 已核实事实

- `origin/main` = `952a44f`（b262 已合，`VERSION=0.3.128`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（应为 `0.3.128` → `0.3.129`）。
- `tools/doctor.h` 第 72–86 行 `helpText()`：第 80 行 `"  --json            单行 JSON 输出，固定字段；不能与 --tsv 同用\n"`，第 83 行 `"  --version         打版本号\n"`，第 84 行 `"  --selftest        在临时目录里跑内置自检\n"`。
- `tools/doctor.cpp` 第 929–935 行 `main()` 的 `--version` 预扫：`for (int i = 1; i < argc; ++i) { if (std::string(argv[i]) == "--version") { std::cout << "huixin-doctor " << HUIXIN_VERSION << '\n'; return 0; } }`。`HUIXIN_VERSION` 是 CMake 注入的编译期宏，不读盘。
- 当前行为（`origin/main` 构建产物）：`./build/huixin-doctor --version` 与 `./build/huixin-doctor --version --json` 都输出 `huixin-doctor 0.3.128` 退 0；`./build/huixin-doctor --version=1` 退 2、stdout 零字节、stderr 非空；`./build/huixin-doctor --version --json=1` 输出文本 `huixin-doctor 0.3.128` 退 0。
- `./build/huixin-doctor --selftest` 当前末行 `total=19 pass=19 fail=0`；`./scripts/check-cli-selftest.sh` 当前末行 `total=36 pass=36 fail=0`；`bash scripts/check-deb.sh build/huixin-ime_<版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`（开工以实测为准）。
- `selftest()`（`tools/doctor.cpp` 约 390–418 行）已把 `HOME`/`XDG_DATA_HOME`/`XDG_CONFIG_HOME` 指向 `mkdtemp` 出来的 `tempRoot` 下子目录，并在结尾恢复；第 1 条断言（约 427–438 行）核对 `--help` 里 `"  --selftest        在临时目录里跑内置自检"` 原文。新增子进程断言可沿用 `std::filesystem::read_symlink("/proc/self/exe", ec)` 取自身路径（与 `tools/dict.cpp` 自检同口径），子进程里显式把 `XDG_CONFIG_HOME`/`XDG_DATA_HOME` 指向 `tempRoot` 下**尚不存在**的新路径（如 `tempRoot + "/ver-conf"`、`tempRoot + "/ver-data"`），跑完 `std::filesystem::exists()` 仍为 false。

## 要做

1. `tools/doctor.cpp` `main()` 的 `--version` 预扫（第 929–935 行）：遍历 argv 收集 `has_version` 与 `has_json`（只认精确字面量 `--version` / `--json`，`--version=1`、`--json=1` 不算）；`has_version` 为真时，`has_json` 打单行 `{"version":"<HUIXIN_VERSION>"}\n`，否则仍打 `huixin-doctor <HUIXIN_VERSION>\n`，都退 0。
2. `--version` 仍优先于所有入口：`--version --json`、`--json --version`、`--version --json --quiet`、`--json --dir <tmp> --version` 都只打版本 JSON 行退 0，不跑诊断、不碰任何目录。
3. 精确字面量边界：`--version --json=1` 打文本 `huixin-doctor <ver>` 退 0；`--version=1` 仍按未知选项退 2、stdout 零字节、stderr 非空；`--json` / `--tsv` / `--quiet` / `--dir` 各口径与输出一字不变。
4. `tools/doctor.h` `helpText()`（第 72–86 行）：`--version` 行改为 `--version         打版本号（配合 --json 输出单行 JSON {"version":"…"}）`，`--json` 行注明「配合 --version 输出单行 JSON」（文案可微调，语义必须写到 `--version --json`）；selftest 第 1 条的帮助断言同步（仍须含 `--selftest` 那一行原文）。
5. `--selftest` 新增一条（放在「临时根已清理」之前）：用 `/proc/self/exe` 起子进程，`XDG_CONFIG_HOME`/`XDG_DATA_HOME` 指向 `tempRoot` 下不存在的路径，跑 `--version`、`--version --json`、`--json --version`、`--version --json --quiet`、`--json --dir <tempRoot>/empty-root --version`、`--version --json=1`、`--version=1`，核对：前四条与 `--json --dir … --version` 的 stdout 恰为 `{"version":"<HUIXIN_VERSION>"}` 单行（`--version` 恰为 `huixin-doctor <HUIXIN_VERSION>` 单行）、rc=0、stderr 空；`--version --json=1` 恰为 `huixin-doctor <HUIXIN_VERSION>` 单行、rc=0、stderr 空；`--version=1` rc=2、stdout 零字节、stderr 非空；跑完两个 XDG 路径都不存在。selftest 总数应为 `total=20 pass=20 fail=0`。
6. `--selftest` 其余 19 条、`scripts/check-cli-selftest.sh`（36/36）、`scripts/check-deb.sh`（39/39）全部保持绿。
7. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；本轮 `0.3.128` → `0.3.129`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/doctor.cpp`、`tools/doctor.h`、`VERSION`、`docs/verification/b263.md` 之外的文件；不改 CMakeLists、其它工具。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b263.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/doctor.cpp` 的 `--version --json` 预扫与新 selftest 断言、`tools/doctor.h` 的用法说明；`VERSION` 第三位 +1（`0.3.129`）。
- `docs/verification/b263.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b263.md`、`tools/doctor.cpp`、`tools/doctor.h`）；
  - `cat VERSION` 与 `./build/huixin-doctor --help` 全文（含更新后的 `--version`/`--json` 行）；
  - 空临时 `XDG_CONFIG_HOME=<tmp>/conf`、`XDG_DATA_HOME=<tmp>/data`（都不存在）下，`./build/huixin-doctor --version` 输出 `huixin-doctor <新版本>` 退 0；`--version --json`、`--json --version`、`--version --json --quiet`、`--json --dir <tmp>/empty-root --version` 均只输出 `{"version":"<新版本>"}`、退 0、stderr 空，随后 `find <tmp> -mindepth 1 -print` 无输出；
  - `./build/huixin-doctor --version --json=1` 输出文本 `huixin-doctor <新版本>` 退 0；`./build/huixin-doctor --version=1` 退 2、stdout 零字节、stderr 非空；
  - `./build/huixin-doctor --selftest` 末行 `total=20 pass=20 fail=0`（并贴新增断言那一行 PASS）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–7。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b263.md` 骨架**（节标题 + 口径写满），再改 `tools/doctor.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
