# 任务：b281——huixin-replay --version --json：输出裸版本号单行 JSON（task-b281，Closes #1234）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-replay --version` 输出文本行 `huixin-replay 0.4.9`，`huixin-replay --version --json` 也仍是文本（`runCli()` 的 `--version` 预扫不看 `--json`）。其它 CLI（`huixin-sync`、`huixin-dict`、`huixin-doctor`、`huixin-import`、`huixin-probe`、`huixin-settings`、`huixin-learn-report`、`huixin-panel`、`huixin-theme`、`huixin-typos`）早已统一：同一 argv 同时带精确字面量 `--version` 与 `--json` 时输出单行 JSON `{"version":"<版本号>"}`（裸版本号，与 `cat VERSION` 相同），退 0。本单给 `huixin-replay` 补齐，便于脚本统一取版本。

## 已核实事实

- `origin/main` = `99e7b11`（b280 已合），`cat VERSION` = `0.4.9`。开工先现读，第三位 +1（`0.4.9` → `0.4.10`）。
- `tools/replay.cpp:3616-3623` `runCli()` 的 `--version` 预扫：

  ```cpp
  for (int i = 1; i < argc; ++i) {
      if (std::string(argv[i]) == "--version") {
          out << "huixin-replay " << HUIXIN_VERSION << '\n';
          return 0;
      }
  }
  ```

  只打文本，不认 `--json`。`HUIXIN_VERSION` 是 CMake 注入的编译期宏，不读盘。
- `tools/replay.cpp:531-548` `printUsage()` 的 `--version` 行是 `"  --version          打版本号\n"`，没提 `--json`。
- 当前行为（`origin/main` 构建产物）：`./build/huixin-replay --version` 与 `./build/huixin-replay --version --json` 都输出 `huixin-replay 0.4.9` 退 0；`--version` 优先于 `--bogus`（已有断言）。
- `./build/huixin-replay --selftest` 当前末行 `total=20 pass=20 fail=0`；`bash scripts/check-cli-selftest.sh` 末行 `total=40 pass=40 fail=0`；`bash scripts/check-deb.sh build/huixin-ime_0.4.9_amd64.deb` 末行 `total=40 pass=40 fail=0`。
- `--selftest` 里已有 `invoke()` 辅助与 `versionLine` 断言（`tools/replay.cpp:3675-3693`），新断言直接沿用同一 `invoke()`。

## 要做

1. `tools/replay.cpp` `runCli()` 的 `--version` 预扫（第 3616-3623 行）：遍历 argv 收集 `hasVersion` 与 `hasJson`（只认精确字面量 `--version` / `--json`，`--version=1`、`--json=1` 不算）；`hasVersion` 为真时，`hasJson` 打单行 `{"version":"<HUIXIN_VERSION>"}\n`，否则仍打 `huixin-replay <HUIXIN_VERSION>\n`，都退 0。
2. `--version` 仍优先于所有入口：`--version --json`、`--json --version`、`--version --json --selftest`、`--bogus --version --json` 都只打版本行退 0，stderr 空。
3. 精确字面量边界：`--version --json=1` 打文本 `huixin-replay <ver>` 退 0；`--version=1` 仍走未知参数退 2、stdout 零字节、stderr 非空；不带 `--version` 时 `--json` 没有新含义（仍按原有未知参数行为退 2，报错文案不变）。
4. `printUsage()`（第 531-548 行）：`--version` 行改为 `--version          打版本号（配合 --json 输出单行 JSON {"version":"…"}）`（文案可微调，语义必须写到 `--version --json`）。
5. `--selftest` 新增 3 条断言（沿用 `invoke()`）：
   - `--version --json` 与 `--json --version`：stdout 恰为 `{"version":"<HUIXIN_VERSION>"}\n`、rc=0、stderr 空；
   - `--version --json=1`：stdout 恰为 `huixin-replay <HUIXIN_VERSION>\n`、rc=0、stderr 空；
   - `--version=1`：rc=2、stdout 空、stderr 非空。
   新增后末行应为 `total=23 pass=23 fail=0`。
6. 既有 20 条断言、`scripts/check-cli-selftest.sh`（40/40）、`scripts/check-deb.sh`（40/40）全部保持绿。
7. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1，应为 `0.4.9` → `0.4.10`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只改 `tools/replay.cpp`、`VERSION`、`docs/verification/b281.md`；不改其它工具、`CMakeLists.txt`、`src/`。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b281.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/replay.cpp` 的 `--version --json` 预扫、用法说明与 selftest 三条新断言；`VERSION` 第三位 +1。
- `docs/verification/b281.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b281.md`、`tools/replay.cpp`）；
  - `cat VERSION` 与 `./build/huixin-replay --help` 里含 `--version` 的那几行；
  - `./build/huixin-replay --version` 输出 `huixin-replay <新版本>` 退 0；`--version --json`、`--json --version` 输出 `{"version":"<新版本>"}` 单行、退 0、stderr 空；`--version --json=1` 输出文本；`--version=1` 退 2、stdout 零字节、stderr 非空；
  - `./build/huixin-replay --selftest` 末行 `total=23 pass=23 fail=0`（并贴新增断言那几行 PASS）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=40 pass=40 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=40 pass=40 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–7。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b281.md` 骨架**（节标题 + 口径写满），再改 `tools/replay.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
