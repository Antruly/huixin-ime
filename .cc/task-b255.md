# 任务：b255——huixin-panel --version：输出版本号（task-b255，Closes #1150）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

仓库里其它 CLI 工具（`huixin-settings`、`huixin-dict`、`huixin-sync`、`huixin-learn-report`、`huixin-doctor`、`huixin-import`、`huixin-phrases-gui`）都有 `--version`，只有 `huixin-panel` 没有：`--version` 被当成未知参数，打用法到 stderr 并退 2。本单补 `--version`：argv 里出现精确字面量 `--version` 时打印 `huixin-panel <VERSION>` 退 0，不建窗、不需要 `DISPLAY`、不建锁/socket/配置；优先于其它参数；`--version=1` 仍按未知参数退 2、stdout 零字节；`--selftest` 六字段输出不变；帮助加一行。

## 已核实事实

- `origin/main` = `287a4a4`（`VERSION=0.3.120`；开工 `cat VERSION` 现读后第三位 +1，应为 `0.3.120` → `0.3.121`）。
- `CMakeLists.txt`（`287a4a4`）：
  - 第 475–482 行 `add_executable(huixin-panel tools/panel/main.cpp tools/panel/panel.cpp tools/panel/panel.h)`，第 480 行 `set_target_properties(huixin-panel PROPERTIES AUTOMOC ON)`，第 481 行 `target_link_libraries(huixin-panel PRIVATE Qt5::Widgets Qt5::DBus)`，第 482 行 `target_compile_options(huixin-panel PRIVATE -Wall -Wextra)`；**没有** `HUIXIN_VERSION` 编译定义。
  - 第 489–491 行 `target_compile_definitions(huixin-phrases-gui PRIVATE HUIXIN_VERSION="${PROJECT_VERSION}")` 是现成写法，照抄。
- `tools/panel/panel.h` 第 3–10 行是 Qt 头文件与 `<memory>`、`<vector>`，没有 `<string>`；第 37–59 行是函数声明区（`panelConfigPath()` / `panelLockPath()` / `panelSocketPath()` / `sendCommand()` / `panelWindowFlags()` / `kClickGuardMs` / `shouldHideForIm()` / `runSelftest()`），第 58 行是 `/// 不建窗，验证配置、锁、D-Bus、按钮映射、窗口标志与点击保护。`，第 59 行是 `int runSelftest();`。
- `tools/panel/panel.cpp` 第 34 行已有 `#include <string>`；第 785 行起 `int runSelftest()` 输出 6 个字段 `selftest: config=… lock=… dbus=… map=… click_hides=… no_accept_focus=…`（第 795–801 行）。
- `tools/panel/main.cpp` 第 23–32 行 `usage()`（第 25 行起依次 `--show`、`--hide`、`--toggle`、`--reset-position`、`--autostart`、`--selftest`、`-h, --help`）；第 72 行 `int main(int argc, char **argv) {`；第 73 行 `huixin::panel::Options options;`；第 74–94 行解析循环，未识别的参数在第 90–91 行 `usage(std::cerr); return kExitUsage;`。当前实测 `env -u DISPLAY ./build/huixin-panel --version` 把用法打到 stderr、退出码 2、stdout 0 字节。
- 其它工具的做法（照此语义）：`tools/settings.cpp` 第 5802–5809 行、`tools/sync.cpp` 第 14293–14299 行，`main()` 开头先遍历 argv 找精确 `--version`，命中就打印并退 0；实测 `./build/huixin-settings --version --help` 只打 `huixin-settings 0.3.120`、退 0。
- `./build/huixin-panel --selftest` 当前输出 `selftest: config=ok lock=ok dbus=na map=ok click_hides=0 no_accept_focus=1`（`dbus` 在本机会话总线可达时为 `ok`，否则 `na`），退 0。
- `scripts/check-cli-selftest.sh` 当前末行 `total=36 pass=36 fail=0`，`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `CMakeLists.txt` 第 482 行后加 `target_compile_definitions(huixin-panel PRIVATE HUIXIN_VERSION="${PROJECT_VERSION}")`（与 `huixin-phrases-gui` 第 489–491 行同写法）。
2. `tools/panel/panel.h`：头文件区加 `#include <string>`；在第 58 行注释与第 59 行 `int runSelftest();` 之前加声明（注释写「版本行：huixin-panel <版本>，不带换行」）`std::string versionText();`。`tools/panel/panel.cpp` 在 `runSelftest()`（第 785 行）之前实现：`std::string versionText() { return std::string("huixin-panel ") + HUIXIN_VERSION; }`。
3. `tools/panel/main.cpp`：
   - `usage()` 第 24 行 `用法: huixin-panel [选项]` 之后、第 25 行 `--show` 之前加 `  --version          打版本号\n`；其余行文案与顺序不动。
   - `main()` 第 73 行 `huixin::panel::Options options;` 之前加预扫：`for (int i = 1; i < argc; ++i) { if (std::strcmp(argv[i], "--version") == 0) { std::cout << huixin::panel::versionText() << '\n'; return kExitOk; } }`。命中时直接返回，不解析其它参数、不建 `QApplication`、不碰锁/socket/配置/`DISPLAY`。
   - `--version=1` 不命中预扫，仍按未知参数走第 90–91 行：usage 到 stderr、退 2、stdout 0 字节。
4. 不改 `--show`/`--hide`/`--toggle`/`--reset-position`/`--autostart`/`--selftest` 行为与 `runSelftest()` 输出六字段；不改 `panel.h` 第 47–59 行既有声明语义。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`；不启动 `huixin-panel` 真窗口、不碰 `fcitx5` / 用户桌面。
- 不改 `CMakeLists.txt`、`tools/panel/panel.h`、`tools/panel/panel.cpp`、`tools/panel/main.cpp`、`VERSION`、`docs/verification/b255.md` 之外的文件；不改面板窗口标志、点击保护、拖拽与 D-Bus 逻辑。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b255.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `CMakeLists.txt` 的 `HUIXIN_VERSION` 定义、`panel.h`/`panel.cpp` 的 `versionText()`、`main.cpp` 的用法行与 `--version` 预扫；`VERSION` 第三位 +1。
- `docs/verification/b255.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `CMakeLists.txt`、`VERSION`、`docs/verification/b255.md`、`tools/panel/main.cpp`、`tools/panel/panel.cpp`、`tools/panel/panel.h`）；
  - `cat VERSION` 与 `./build/huixin-panel --help` 全文（含 `--version          打版本号` 行）；
  - `./build/huixin-panel --version` 的 stdout 与退出码（`huixin-panel <新版本>`、退 0）；
  - `env -u DISPLAY XDG_CACHE_HOME=<tmp>/cache XDG_CONFIG_HOME=<tmp>/conf ./build/huixin-panel --version` 的 stdout 与退出码，以及其后 `find <tmp> -type f` 为空（没有生成 `panel.lock`/`panel.sock`/`panel.conf`）；
  - `./build/huixin-panel --version --show`、`./build/huixin-panel --show --version`、`./build/huixin-panel --version --help` 均只打版本行、退 0；
  - `./build/huixin-panel --version=1`：退 2，`stdout` 字节数（`wc -c`）为 0，stderr 首行为 `用法: huixin-panel [选项]`；
  - `./build/huixin-panel --selftest` 输出六字段、退 0；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b255.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `CMakeLists.txt` 或 `tools/panel/main.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
