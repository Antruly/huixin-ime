# 任务：b257——huixin-panel --status：不开窗查询是否在运行（task-b257，Closes #1157）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-panel` 已有 `--version` 与 `--selftest`，但没有只读的运行状态查询：脚本或开机自启逻辑想知道悬浮工具条现在有没有实例在跑，只能自己看 `panel.lock` 或 `pgrep`。本单补 `huixin-panel --status`：不建窗、不需要 `DISPLAY`、不建缓存/配置目录，按主进程同一套单实例锁判定输出 `running=1` 或 `running=0`，退 0。

## 已核实事实

- `origin/main` = `aca90e4`（b255 已合，`VERSION=0.3.121`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（应为 `0.3.121` → `0.3.122`）。
- `tools/panel/panel.h`：第 3–10 行 Qt 与 `<memory>`/`<string>`/`<vector>`；第 39–43 行 `panelConfigPath()` / `panelLockPath()` / `panelSocketPath()`；第 59–60 行 `/// 版本行：huixin-panel <版本>，不带换行。` 与 `std::string versionText();`；第 62–63 行 `runSelftest()`。已有 `#include <QString>`。
- `tools/panel/panel.cpp`：第 111 行 `QString panelLockPath() { return cacheBaseDir() + "/huixin/panel.lock"; }`；第 113 行 socket 路径；第 699–717 行 `selftestLock()`（`QLockFile first(path); tryLock(0)` → `second.tryLock(0)` 必须失败 → `first.unlock()` → `third.tryLock(0)` 必须成功）；第 785 行 `versionText()`；第 789–830 行 `runSelftest()` 输出六字段 `selftest: config=… lock=… dbus=… map=… click_hides=… no_accept_focus=…` 并按六个布尔量返回 0/1。
- `tools/panel/main.cpp`：第 23–32 行 `usage()`（第 25 行 `  --version          打版本号`，第 31 行 `--selftest`）；第 73 行 `int main(int argc, char **argv) {`；第 74–78 行 `--version` 预扫（命中打版本行退 0）；第 79–104 行解析循环（`--help`、`--selftest`、`parseMode`、未知参数退 2）；第 106–110 行 `help` 与 `Selftest` 分派；第 111–118 行主锁：`QDir().mkpath(QFileInfo(lockPath).absolutePath()); QLockFile lock(lockPath); lock.setStaleLockTime(30 * 1000); if (!lock.tryLock(100)) { … }`。
- `tools/panel/panel.cpp` 顶部已有 `#include <QLockFile>` 相关依赖（Qt5::Core），`panel.h` 已带 `<QString>`；`CMakeLists.txt` 不需要改。
- 当前 `env -u DISPLAY ./build/huixin-panel --status` 走未知参数：用法打到 stderr、退 2、stdout 零字节；`./build/huixin-panel --selftest` 输出六字段、退 0，末行 `selftest: config=… lock=… dbus=… map=… click_hides=… no_accept_focus=…`；`./build/huixin-panel --version` 输出 `huixin-panel 0.3.121`。
- `./scripts/check-cli-selftest.sh` 当前末行 `total=36 pass=36 fail=0`；`bash scripts/check-deb.sh build/huixin-ime_<版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `tools/panel/panel.h`：在 `panelSocketPath()` 声明之后加 `/// 只读查询该单实例锁是否被其它实例持有（锁文件或目录不存在算没在跑，不建目录、不改文件）。` 与 `bool panelRunning(const QString &lockPath);`。
2. `tools/panel/panel.cpp` 在 `versionText()` 之前实现 `bool panelRunning(const QString &lockPath)`：
   - `QFileInfo info(lockPath); if (!info.exists()) return false;`（不 `mkpath`、不碰配置）；
   - `QLockFile probe(lockPath); probe.setStaleLockTime(30 * 1000); if (probe.tryLock(0)) { probe.unlock(); return false; } return true;`（与 `main.cpp` 第 115 行同一 stale 口径）。
   - 不改 `panelLockPath()`/`panelSocketPath()`/`sendCommand()`/窗口逻辑。
3. `tools/panel/main.cpp`：
   - `usage()` 在 `--version` 那行之后加 `  --status           查询工具条是否在运行（running=1|0），不开窗、不需要 DISPLAY\n`，其余行文案与顺序不动。
   - 解析循环新增 `bool status = false;`（放在 options 声明旁）：`if (std::strcmp(arg, "--status") == 0) { status = true; continue; }`，位置在 `--selftest` 分支之前/后均可；重复 `--status` 幂等。
   - 循环结束后：`if (status && options.mode != Mode::Run) { usage(std::cerr); return kExitUsage; }`（与 `--selftest`/`--show`/`--hide`/`--toggle`/`--reset-position`/`--autostart` 同用一律退 2、stdout 零字节）；`if (status) { if (options.help) { usage(std::cout); return kExitOk; } std::cout << "running=" << (huixin::panel::panelRunning(huixin::panel::panelLockPath()) ? '1' : '0') << '\n'; return kExitOk; }` 放在 `help` 判定之前或之后按语义写清：`--status --help` 打帮助退 0、不打 running 行（两者写进文档实测）。`--status` 不进入后续 `mkpath`/主锁/QApplication/DISPLAY 检查。
   - `--version` 预扫留在最前面（`--version --status` 只打版本行退 0）；`--status=1` 仍落未知参数退 2、stdout 零字节。
4. `--selftest` 六字段输出与退出码不变；把 `panelRunning` 的空文件/持锁/解锁三态折进 `selftestLock()`（或 `lockOk`）判定：临时目录里锁文件不存在时 `panelRunning` 为 false 且不建文件，`first` 持锁期间 `panelRunning` 为 true，`first.unlock()` 后为 false。不改 `runSelftest()` 的打印字段。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/panel/panel.h`、`tools/panel/panel.cpp`、`tools/panel/main.cpp`、`VERSION`、`docs/verification/b257.md` 之外的文件；不改窗口标志、点击保护、拖拽、D-Bus 与 socket 逻辑。
- 不启动 `huixin-panel` 真窗口（只允许 `--version`/`--status`/`--selftest`/`--help` 与错误路径），不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖；脚本里不调用 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b257.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/panel/panel.h` 的 `panelRunning` 声明、`panel.cpp` 实现与 `selftestLock()` 折入、`main.cpp` 的 `--status` 解析/分派与用法行；`VERSION` 第三位 +1。
- `docs/verification/b257.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b257.md`、`tools/panel/main.cpp`、`tools/panel/panel.cpp`、`tools/panel/panel.h`）；
  - `cat VERSION` 与 `./build/huixin-panel --help` 全文（含 `--status` 行）；
  - `./build/huixin-panel --version` 的 stdout 与退出码；`./build/huixin-panel --version --status` 只打版本行、退 0；
  - 空临时 `XDG_CACHE_HOME=<tmp>/cache`（目录不存在）下 `env -u DISPLAY ./build/huixin-panel --status`：stdout `running=0`、退 0，随后 `find <tmp> -type f -o -type d` 为空（没有生成任何目录/文件）；
  - 用临时 `XDG_CACHE_HOME` 下的 `huixin/panel.lock` 造「有实例」夹具（例如用 `python3` 或 `QLockFile` 语义：锁文件内容含一个存活的 PID 与本机 hostname；或写一个最小 `python3 -c` 持锁进程）后跑 `env -u DISPLAY ./build/huixin-panel --status`：stdout `running=1`、退 0；进程退出/锁释放后变回 `running=0`（夹具与命令原文都贴出来；不要贴家目录绝对路径）；
  - `./build/huixin-panel --status --show`、`--status --selftest`：退 2、stdout 零字节、stderr 首行 `用法: huixin-panel [选项]`；`--status=1`：退 2、stdout 零字节；`--status --help`：打帮助、退 0、stdout 无 `running=`；
  - `./build/huixin-panel --selftest`：六字段输出与退出码 0，与改动前相同；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b257.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/panel/` 下的源码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
