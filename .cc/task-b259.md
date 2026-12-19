# 任务：b259——huixin-panel --version --json：输出裸版本号单行 JSON（task-b259，Closes #1163）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-panel --version` 输出文本行 `huixin-panel 0.3.124`，脚本要拿版本号还得切空格。本单补 `--version --json`：同一 argv 里同时有精确字面量 `--version` 与 `--json` 时输出单行 JSON `{"version":"0.3.125"}`（裸版本号，与 `cat VERSION` 相同，不含 `huixin-panel ` 前缀），退 0；不建窗、不需要 `DISPLAY`、不建目录。

## 已核实事实

- `origin/main` = `ffe1529`（b258 已合，`VERSION=0.3.124`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（应为 `0.3.124` → `0.3.125`）。
- `tools/panel/main.cpp` 第 23–35 行 `usage()`（第 25 行 `--version`，第 27 行 `--json`）；第 75–81 行 `--version` 预扫（命中即 `std::cout << huixin::panel::versionText() << '\n'` 退 0，完全忽略其它 argv）；第 82–113 行解析循环（第 95–98 行 `--json`）；第 115–118 行 `json && !status` 退 2。
- `huixin-panel` target 编译时已带 `HUIXIN_VERSION` 宏（`CMakeLists.txt:483` `target_compile_definitions(huixin-panel PRIVATE HUIXIN_VERSION="${PROJECT_VERSION}")`），`main.cpp` 里可直接用 `HUIXIN_VERSION`，不需要改 `panel.h` / `panel.cpp` / `CMakeLists.txt`。
- `tools/panel/panel.cpp:789-790`：`versionText()` 返回 `std::string("huixin-panel ") + HUIXIN_VERSION`。
- 当前行为（`origin/main` 构建产物）：`./build/huixin-panel --version` 输出 `huixin-panel 0.3.124` 退 0；`./build/huixin-panel --version --json` 也只打版本行（`--json` 被预扫忽略）退 0；`./build/huixin-panel --json` 打用法到 stderr、退 2、stdout 零字节。
- `./scripts/check-cli-selftest.sh` 当前末行 `total=36 pass=36 fail=0`；`bash scripts/check-deb.sh build/huixin-ime_<版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `tools/panel/main.cpp` `--version` 预扫（第 75–81 行）：先扫出 `bool hasVersion` 与 `bool hasJson`（都只认精确字面量 `--version` / `--json`，`--version=1`、`--json=1` 不算）。`hasVersion` 为真时：若 `hasJson`，输出单行 `{"version":"<HUIXIN_VERSION>"}\n`；否则输出原来的 `huixin::panel::versionText() << '\n'`；两种都退 0。版本字符串不需要转义（只有数字与点）。
2. 其余解析与分派不变：`--version` 仍优先于所有其它参数（`--version --json --status`、`--version --json --show`、`--version --json --selftest` 都只打 JSON 版本行退 0，不打 `running=`、不跑 selftest）；`--json` 不带 `--version` 也不带 `--status` 仍退 2、stdout 零字节；`--json=1`、`--version=1`、`--status=1` 仍按未知参数退 2、stdout 零字节。
3. `usage()`：`--version` 行补 `（配合 --json 输出单行 JSON {"version":"…"}）`，`--json` 行改成「配合 --status 或 --version 输出单行 JSON」；其余行文案与顺序不动。
4. `--version --json` 只读：不 `mkpath`、不建配置/缓存目录、不碰 socket、不需要 `DISPLAY`；空临时 `XDG_CACHE_HOME`/`XDG_CONFIG_HOME` 下跑完目录仍为空。
5. `--status`、`--status --json`、`--selftest` 六字段输出与退出码全部不变。
6. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/panel/main.cpp`、`VERSION`、`docs/verification/b259.md` 之外的文件；不改 `panel.h`/`panel.cpp`、`CMakeLists.txt`、窗口逻辑、锁/socket/D-Bus 代码。
- 不启动 `huixin-panel` 真窗口（只允许 `--version`/`--status`/`--selftest`/`--help` 与错误路径），不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b259.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/panel/main.cpp` 的 `--version --json` 预扫与用法行；`VERSION` 第三位 +1。
- `docs/verification/b259.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b259.md`、`tools/panel/main.cpp`）；
  - `cat VERSION` 与 `./build/huixin-panel --help` 全文（含更新后的 `--version`/`--json` 行）；
  - 空临时 `XDG_CACHE_HOME=<tmp>/cache`、`XDG_CONFIG_HOME=<tmp>/conf`（都不存在）下，逐个跑：`./build/huixin-panel --version`（文本行 `huixin-panel <新版本>`、退 0）、`./build/huixin-panel --version --json`、`./build/huixin-panel --json --version`、`./build/huixin-panel --version --json --status`、`./build/huixin-panel --version --json --show`（四条均只输出 `{"version":"<新版本>"}`、退 0、stderr 0 字节），随后 `find <tmp> -mindepth 1 -print` 无输出；
  - 错误路径：`./build/huixin-panel --json`（不带 --status/--version）退 2、stdout 零字节、stderr 首行 `用法: huixin-panel [选项]`；`--json=1`、`--version=1`、`--status=1` 各退 2、stdout 零字节；
  - 回归：`./build/huixin-panel --status` 输出 `running=1|0` 退 0、`./build/huixin-panel --status --json` 输出 `{"running":0}` 退 0（空缓存根）、`./build/huixin-panel --selftest` 六字段输出与退出码 0、与改动前相同；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–6。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b259.md` 骨架**（节标题 + 口径写满），再改 `tools/panel/main.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
