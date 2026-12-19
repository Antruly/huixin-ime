# 任务：b260——huixin-theme --version --json：输出裸版本号单行 JSON（task-b260，Closes #1166）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-theme --version` 输出文本行 `huixin-theme 0.3.125`，`huixin-theme --version --json` 也仍是文本（`--version` 预扫在 `--json` 解析之前）。本单给 `huixin-theme` 补 `--version --json`：同一 argv 里同时有精确字面量 `--version` 与 `--json` 时输出单行 JSON `{"version":"0.3.126"}`（裸版本号，与 `cat VERSION` 相同），退 0；不建目录、不写盘。

## 已核实事实

- `origin/main` = `b62865b`（b259 已合，`VERSION=0.3.125`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（应为 `0.3.125` → `0.3.126`）。
- `tools/huixin-theme` 是 Bash 脚本：第 28 行 `built_version='@HUIXIN_VERSION@'`（构建时被 CMake 替换，仓库里直接跑时仍是占位符）；第 30–46 行 `theme_version()`（`built_version` 非占位符就用它，否则读 `${script_dir}/../VERSION`，都拿不到打 `error=无法确定版本号` 退 1）。
- `tools/huixin-theme` 第 48–56 行 `--version` 预扫：`for arg in "$@"; do if [ "$arg" = "--version" ]; then ... printf 'huixin-theme %s\n' "$ver"; exit 0; fi; done`。
- `tools/huixin-theme` 第 73–90 行 `usage()`（第 75 行 `[--json] [--quiet]`，第 82 行 `--json`，第 84 行 `--version`）；`--selftest` 第 711–720 行测 `--version` 输出与不建目录，当前 `./build/huixin-theme --selftest` 末行 `total=34 pass=34 fail=0`。
- 当前行为（`origin/main` 构建产物）：`./build/huixin-theme --version` 与 `--version --json` 都输出 `huixin-theme 0.3.125` 退 0。
- `./scripts/check-cli-selftest.sh` 当前末行 `total=36 pass=36 fail=0`（对每个工具只要求 `--selftest` 末行是 `total=N pass=N fail=0`）；`bash scripts/check-deb.sh build/huixin-ime_<版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `tools/huixin-theme` `--version` 预扫（第 48–56 行）：先遍历 argv 收集 `has_version` 与 `has_json`（只认精确字面量 `--version` / `--json`，`--version=1`、`--json=1` 不算）；`has_version` 为真时取 `theme_version`（失败仍退 1），`has_json` 为真打单行 `{"version":"<ver>"}\n`，否则仍打 `huixin-theme <ver>\n`，都退 0。
2. `--version` 仍优先于所有入口：`--json --version`、`--version --json --quiet`、`--json list --version` 都只打版本 JSON 行退 0。
3. `usage()`：`--json` 行与 `--version` 行补 `--version --json` 输出单行 JSON 的说明（如 `--version 打版本号（配合 --json 输出 {"version":"…"}）`），其余行不动。
4. `--selftest`（第 711–720 行一带）：保留原 `--version` 断言，新增一条断言，在空临时目录（`XDG_CONFIG_HOME`/`XDG_DATA_HOME` 不存在）下跑 `--version --json`，校验退 0、stdout 恰为 `{"version":"<ver>"}` 单行、stderr 空、临时目录仍为空；selftest 总数应为 `total=35 pass=35 fail=0`。
5. `--selftest` 其余 34 条、`scripts/check-cli-selftest.sh`（36/36）、`scripts/check-deb.sh`（39/39）全部保持绿。
6. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/huixin-theme`、`VERSION`、`docs/verification/b260.md` 之外的文件；不改 CMakeLists、其它工具。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b260.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/huixin-theme` 的 `--version --json` 预扫、用法说明与 selftest 第 35 条；`VERSION` 第三位 +1。
- `docs/verification/b260.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b260.md`、`tools/huixin-theme`）；
  - `cat VERSION` 与 `./build/huixin-theme --help` 全文（含更新后的 `--json`/`--version` 行）；
  - 空临时 `XDG_CONFIG_HOME=<tmp>/conf`、`XDG_DATA_HOME=<tmp>/data`（都不存在）下，`./build/huixin-theme --version` 输出 `huixin-theme <新版本>` 退 0；`--version --json`、`--json --version`、`--version --json --quiet`、`--json list --version` 均只输出 `{"version":"<新版本>"}`、退 0、stderr 空，随后 `find <tmp> -mindepth 1 -print` 无输出；
  - 把 `tools/huixin-theme` 复制到没有 `VERSION` 的临时目录（路径脱敏）跑 `--version --json`：退 1、stdout 零字节、stderr 含 `error=`（证明取版本失败时 JSON 分支不吐半行）；
  - `./build/huixin-theme --selftest` 末行 `total=35 pass=35 fail=0`（并贴新增断言那一行 PASS）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–6。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b260.md` 骨架**（节标题 + 口径写满），再改 `tools/huixin-theme`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
