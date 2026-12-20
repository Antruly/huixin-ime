# 任务：b282-r2——huixin-phrases-gui --version --json 输出裸版本号单行 JSON（task-b282-r2，Closes #1237）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

其余用户态 CLI（`huixin-sync`、`huixin-dict`、`huixin-doctor`、`huixin-import`、`huixin-probe`、`huixin-settings`、`huixin-learn-report`、`huixin-panel`、`huixin-theme`、`huixin-typos`、`huixin-replay`）已统一：同一 argv 同时带精确字面量 `--version` 与 `--json` 时输出单行 JSON `{"version":"<版本号>"}`（裸版本号，与 `cat VERSION` 相同），退 0。`huixin-phrases-gui` 是最后一个没补齐的，本单补齐。原 b282（简拼排序）已判退，本单不复用它任何口径。

## 已核实事实

- `origin/main` = `6086790`（b281 已合），该 commit 的 `VERSION` 现读为 `0.4.10`（`git show origin/main:VERSION`）。开工先把 `VERSION` 第三位 +1（`0.4.10` → `0.4.11`）。
- 当前行为（`origin/main` 构建产物，`./build/huixin-phrases-gui` 由 `CMakeLists.txt:477-481` 定义，注入 `HUIXIN_VERSION="${PROJECT_VERSION}"`）：

  ```text
  $ ./build/huixin-phrases-gui --version
  huixin-phrases-gui 0.4.10
  $ ./build/huixin-phrases-gui --version --json
  未知参数: --json
  ...退 2
  ```

- `tools/phrases_gui/main.cpp:304-309` `Options` 只有 `path/hasPath/help/version/selftest`，没有 `json`；`parseArgs()`（`:320-359`）不认 `--json`，落到末尾 `未知参数: <arg>` 退 2。`main()`（`:843-861`）里 `--help` 先于 `--version`，`--version` 打文本行、退 0；`--selftest` 直接 `runSelftest()`。
- `usage()` 在 `:311-318`；`--version` 行是 `"  --version      打版本号\n"`，没提 `--json`。
- `runSelftest()`（`:387-` 起）已用 `check(name, ok, detail)` 计分，当前 3 条，末行 `total=3 pass=3 fail=0`；已有直接调 `parseArgs()` 的断言模式（见其第 3 条 `--path` 用例）。
- 参考实现：`tools/replay.cpp` 的 `--version --json`（b281 刚合）——精确字面量判定，`--version --json=1` 仍走文本，`--json` 不带 `--version` 仍是未知参数退 2、stdout 零字节、stderr 非空。
- 基线：`./scripts/build.sh` 通过；`bash scripts/check-cli-selftest.sh` 末行 `total=40 pass=40 fail=0`（该脚本覆盖 10 个工具，不含 phrases-gui，本单不动它）；`bash scripts/check-deb.sh build/huixin-ime_0.4.10_amd64.deb` 末行 `total=40 pass=40 fail=0`。

## 要做

1. `tools/phrases_gui/main.cpp` 加一个版本预扫帮助函数（例如 `int handleVersionArgs(int argc, const char *const *argv, std::ostream &out)`）：遍历 argv 只认精确字面量 `--version` 与 `--json`（`--version=1`、`--json=1` 不算），`--version` 命中时：`--json` 也在 → 输出单行 `{"version":"<HUIXIN_VERSION>"}`（裸版本号，与 `cat VERSION` 相同），否则输出 `huixin-phrases-gui <HUIXIN_VERSION>`，都退 0；没有 `--version` 时返回一个「未处理」值，让流程继续走 `parseArgs()`。
2. `main()` 在 `parseArgs()` **之前**调用它。`--version` 优先于 `--selftest`、`--path` 与未知参数：`--version --json`、`--json --version`、`--version --json --selftest`、`--version --bogus`、`--version --json=1` 都只打版本行退 0、stderr 空（与 `huixin-probe` / `huixin-replay` 现在的行为一致）。原 `if (options.version)` 分支可保留作兜底，但正常路径由预扫先返回。
3. 精确字面量边界：不带 `--version` 的 `--json`（含 `--json --path x`）仍走 `parseArgs()` 未知参数路径退 2、stdout 零字节、stderr 非空、文案 `未知参数: --json` 不变，别让它走到启动 Qt 窗口那一步；`--version=1` 同理退 2。
4. `usage()` 的 `--version` 行改为 `--version      打版本号（配合 --json 输出单行 JSON {"version":"…"}）`。
5. `runSelftest()` 新增 3 条断言（沿用 `check()`，用 `std::ostringstream` 接预扫输出，构造 `const char *argv[]` 假参数直接调帮助函数），改后末行 `total=6 pass=6 fail=0`：
   - `--version --json` 与 `--json --version`：输出恰为 `{"version":"<HUIXIN_VERSION>"}\n`、返回 0；
   - `--version --json=1`：输出恰为 `huixin-phrases-gui <HUIXIN_VERSION>\n`、返回 0；
   - 单独 `--json`：预扫返回「未处理」，且 `parseArgs()` 返回 false、错误文案为 `未知参数: --json`。
6. `VERSION` 第三位 +1（`0.4.10` → `0.4.11`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只改 `tools/phrases_gui/main.cpp`、`VERSION`、`docs/verification/b282.md`；不改 `CMakeLists.txt`、`src/`、其它工具、`scripts/`。
- 不启动真窗口（不实例化 `QApplication` 的路径已验证；跑 `--selftest`/`--version`/`--help` 不建窗）、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b282.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/phrases_gui/main.cpp` 的 `--version --json`、用法说明与 selftest 三条新断言；`VERSION` 第三位 +1。
- `docs/verification/b282.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b282.md`、`tools/phrases_gui/main.cpp`）；
  - `cat VERSION` 与 `./build/huixin-phrases-gui --help` 全文（含 `--json` 与 `--version` 新文案）；
  - `./build/huixin-phrases-gui --version` 输出 `huixin-phrases-gui <新版本>` 退 0；`--version --json`、`--json --version`、`--version --json --selftest` 输出 `{"version":"<新版本>"}` 单行、退 0、stderr 空；`--version --json=1` 输出文本退 0；`--version --bogus` 输出文本退 0；`--version=1` 退 2、stdout 零字节、stderr 非空；`--json` 单独退 2、stdout 零字节、stderr 非空；
  - `./build/huixin-phrases-gui --selftest` 末行 `total=6 pass=6 fail=0` 并贴新增断言那几行 PASS；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=40 pass=40 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=40 pass=40 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–6。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 10 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b282.md` 骨架**（节标题 + 口径写满），再改 `tools/phrases_gui/main.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
