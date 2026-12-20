# 任务：b284——check-cli-selftest 覆盖 huixin-phrases-gui 并逐工具断言 --version --json（task-b284，Closes #1245）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`scripts/check-cli-selftest.sh` 是 CI 的「用户态 CLI 冒烟」步骤（`.github/workflows/ci.yml` 三个平台都跑），覆盖 10 个工具但漏了 `huixin-phrases-gui`，且每个工具只验 `--version` 文本行，不验 `--version --json`。b281 / b282-r2 刚把所有工具（含 `huixin-phrases-gui`）的 `--version --json` 统一成单行 `{"version":"<版本号>"}`，脚本里却没有一条断言盯住它。本单把冒烟扩到 11 个工具并补上这条断言。

## 已核实事实

- `origin/main` = `6a60779`（b283 已合），`cat VERSION` = `0.4.12`。开工先现读，第三位 +1（`0.4.12` → `0.4.13`）。
- `scripts/check-cli-selftest.sh`：
  - 第 2 行注释与第 8 行 `usage()` 写的是「十个工具 / 十个用户态 CLI，`--version` / `--selftest` / `--help` / 未知参数」。
  - `tools` 数组在 `:62-73`，10 个名字，最后一个是 `huixin-sync`，没有 `huixin-phrases-gui`。
  - 每个工具 4 条断言：`--version`（`:93-106`，期望 `"<工具名> <VERSION>"`）、`--selftest`、`--help`、未知参数（`:144-155`）；缺失（`:78-84`）与不可执行（`:85-91`）分支各补 4 条 `record_fail`。
  - 当前 `bash scripts/check-cli-selftest.sh` 末行 `total=40 pass=40 fail=0`。
- 当前 `origin/main` 构建产物里，11 个工具执行 `--version --json` 全部输出单行 `{"version":"0.4.12"}`、退 0、stderr 空（`huixin-settings`、`huixin-theme`、`huixin-dict`、`huixin-typos`、`huixin-import`、`huixin-learn-report`、`huixin-doctor`、`huixin-replay`、`huixin-probe`、`huixin-sync`、`huixin-phrases-gui` 实测逐条相同）。
- `huixin-phrases-gui` 在无 `DISPLAY` / `WAYLAND_DISPLAY` 下实测（CI 无 X）：`--version` rc=0 stdout 26 字节 stderr 0；`--selftest` rc=0、末行 `total=6 pass=6 fail=0`、stderr 0；`--help` rc=0、首行 `用法: huixin-phrases-gui [--path <文件>] [--selftest]`、含 `退出码: `、stderr 0；`--no-such-flag` rc=2、stdout 0 字节、stderr 438 字节。它已满足脚本现有 4 项与新增的 `--version --json` 断言，直接加进数组即可。
- 基线：`./scripts/build.sh` 通过；`bash scripts/check-deb.sh build/huixin-ime_0.4.12_amd64.deb` 末行 `total=40 pass=40 fail=0`（本单不改它，保持 40/40）。

## 要做

1. `scripts/check-cli-selftest.sh` 第 2 行注释与 `usage()` 第 8 行：`十个` 改成 `十一个`，并把检查项写成 `--version / --version --json / --selftest / --help / 未知参数`。
2. `tools` 数组（`:62-73`）末尾加 `huixin-phrases-gui`，共 11 个。
3. 在 `--version` 断言块（`:93-106`）之后新增 `--version --json` 断言块：
   - 运行 `"$bin" --version --json > "$out_file" 2> "$err_file"`；
   - 期望 stdout 恰为单行 `{"version":"<VERSION>"}`（用 `version=$(tr -d '[:space:]' < VERSION)`，无空格）；
   - 判定顺序：`rc != 0` → `record_fail "$tool --version --json" "rc=$rc"`；stderr 非空 → `record_fail "$tool --version --json" "stderr 非空"`；输出不符 → `record_fail "$tool --version --json" "输出不符: ${got:-<空>}"`；输出多于一行 → `record_fail "$tool --version --json" "输出不是一行"`；否则 `record_pass "$tool --version --json ($got)"`。
4. 缺失与不可执行两个分支（`:78-84`、`:85-91`）各补一条 `record_fail "$tool --version --json" "缺少二进制"` / `"不可执行"`，与新增断言配对。
5. 除上述外，既有 4 条断言（`--version` / `--selftest` / `--help` / 未知参数）的判定口径与通过文案逐字不变。
6. 改后 `bash scripts/check-cli-selftest.sh` 末行应为 `total=55 pass=55 fail=0`（11 个工具 × 5 项），且输出里有 11 行 `PASS huixin-phrases-gui ...`（含 `PASS huixin-phrases-gui --version (huixin-phrases-gui <新版本>)` 与 `PASS huixin-phrases-gui --version --json ({"version":"<新版本>"})`）。
7. `VERSION` 第三位 +1（`0.4.12` → `0.4.13`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只改 `scripts/check-cli-selftest.sh`、`VERSION`、`docs/verification/b284.md`；不改 `src/`、`data/`、`tools/`、`CMakeLists.txt`、其它脚本。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖；不改变脚本的退出码契约（全过 0、有 FAIL 1、用法错 2）与 `total=/pass=/fail=` 汇总格式。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b284.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `scripts/check-cli-selftest.sh` 的 11 工具数组与逐工具 `--version --json` 断言；`VERSION` 第三位 +1。
- `docs/verification/b284.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b284.md`、`scripts/check-cli-selftest.sh`）；
  - `cat VERSION`；
  - `bash scripts/check-cli-selftest.sh` 的 `PASS huixin-phrases-gui` 五行与末行 `total=55 pass=55 fail=0`（退出码 0），并 `grep -c 'PASS .* --version --json'` 数出 11；
  - 无 `DISPLAY` / `WAYLAND_DISPLAY` 下跑 `bash scripts/check-cli-selftest.sh` 仍 `total=55 pass=55 fail=0`（`env -u DISPLAY -u WAYLAND_DISPLAY`），证明 CI headless 可过；
  - 反例演示：临时目录放一个假 `build`（不必要，可选）或直接贴脚本断言分支覆盖说明；至少贴 `bash scripts/check-cli-selftest.sh --help` 输出体现「十一个」，以及传不存在的构建目录 `bash scripts/check-cli-selftest.sh /nonexistent-dir` 的末行 `total=55 pass=0 fail=55`（缺失分支每条工具 5 项都计 FAIL）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.4.13_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.4.13_amd64.deb` 末行 `total=40 pass=40 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–7。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 10 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b284.md` 骨架**（节标题 + 口径写满），再改 `scripts/check-cli-selftest.sh`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
