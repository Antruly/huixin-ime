# 任务：b285——check-deb.sh 覆盖全部用户态 CLI（task-b285，Closes #1248）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`scripts/check-deb.sh` 第 3 节清单只列了 14 个可执行（含探针），漏掉 4 个用户态 CLI：`huixin-dict`、`huixin-import`、`huixin-learn-report`、`huixin-doctor`。它们都装了，但 deb 打包回归时没人盯。本单把这 4 个补进清单。

## 已核实事实

- `origin/main` = `c1e0dbd`（b284 已合），`cat VERSION` = `0.4.13`。开工先现读，第三位 +1（`0.4.13` → `0.4.14`）。
- `scripts/check-deb.sh`：
  - 第 109 行注释写 `# 3. 十个可执行`；
  - 第 110-114 行的 `for f in` 清单是 14 项：`huixin-replay`、`huixin-probe`、`huixin-session-probe`、`huixin-retop-probe`、`huixin-unlearn-probe`、`huixin-learn-probe`、`huixin-jianpin-probe`、`huixin-xrep-probe`、`huixin-config-probe`、`huixin-settings`、`huixin-panel`、`huixin-phrases-gui`、`huixin-sync`、`huixin-typos`，缺 `huixin-dict`、`huixin-import`、`huixin-learn-report`、`huixin-doctor`；
  - 该 for 循环每项 `list_has "./usr/bin/$f"` 命中就 `pass "包含 usr/bin/$f"`，否则 `fail`。
  - 当前 `bash scripts/check-deb.sh build/huixin-ime_0.4.13_amd64.deb` 末行 `total=40 pass=40 fail=0`。
- `CMakeLists.txt` 里这 4 个工具都 `install(TARGETS ... RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})`（`:419` dict、`:399` import、`:446` learn-report、`:459` doctor）；`dpkg-deb -c build/huixin-ime_0.4.13_amd64.deb` 实测含 `./usr/bin/huixin-dict`、`./usr/bin/huixin-import`、`./usr/bin/huixin-learn-report`、`./usr/bin/huixin-doctor` 四个文件。
- 基线：`./scripts/build.sh` 通过；`bash scripts/check-cli-selftest.sh` 末行 `total=55 pass=55 fail=0`。

## 要做

1. `scripts/check-deb.sh` 第 110-114 行的 `for f in` 清单补上 4 项：`huixin-dict`、`huixin-import`、`huixin-learn-report`、`huixin-doctor`（连同换行续行排版与现有一致），清单共 18 项。
2. 第 109 行注释 `# 3. 十个可执行` 改为 `# 3. 十八个可执行`。
3. 除这两处外，其余检查项、判定口径、通过/失败文案、退出码契约（0 全过、1 有 FAIL、2 参数问题）与 `total=/pass=/fail=` 汇总格式逐字不变；脚本其它小节不动。
4. `bash scripts/check-deb.sh build/huixin-ime_0.4.14_amd64.deb` 末行应为 `total=44 pass=44 fail=0`，输出里有 4 行新增的 `PASS 包含 usr/bin/huixin-dict`、`PASS 包含 usr/bin/huixin-import`、`PASS 包含 usr/bin/huixin-learn-report`、`PASS 包含 usr/bin/huixin-doctor`。
5. 构造反例验证新增项真的会红：脚本副本（或用最小假 deb 不可行时说明口径）至少给出 `dpkg-deb -c` 里这 4 项存在 vs 剔除后 `check-deb.sh` 变红的原始行；若做不到假 deb，可贴 `grep -n` 证明清单包含 4 个新名字 + 在现有 deb 上 4 条 PASS 行。
6. `VERSION` 第三位 +1（`0.4.13` → `0.4.14`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只改 `scripts/check-deb.sh`、`VERSION`、`docs/verification/b285.md`；不改 `src/`、`data/`、`tools/`、`CMakeLists.txt`、其它脚本。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面（只读 `dpkg-deb -c/-x/-f` 校验产物属允许，脚本本身已在用）。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b285.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `scripts/check-deb.sh` 的 18 项清单与注释修正；`VERSION` 第三位 +1。
- `docs/verification/b285.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b285.md`、`scripts/check-deb.sh`）；
  - `cat VERSION` 与 `git diff origin/main -- scripts/check-deb.sh`；
  - `bash scripts/check-deb.sh build/huixin-ime_0.4.14_amd64.deb` 的末行 `total=44 pass=44 fail=0`（退出码 0）与新增 4 条 `PASS 包含 usr/bin/huixin-…` 行；
  - `bash scripts/check-deb.sh` 参数缺失时 rc=2 与错误行；`bash scripts/check-deb.sh /nonexistent.deb` rc=2 与错误行（证明契约没变）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.4.14_amd64.deb`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=55 pass=55 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–6。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 10 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b285.md` 骨架**（节标题 + 口径写满），再改 `scripts/check-deb.sh`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
