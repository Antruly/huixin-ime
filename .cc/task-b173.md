# 任务：用户态 CLI 统一 `--version`（task-b173，Closes #890）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b155–b172 把用户态命令行的 `--json`、`--data-dir`、`--path` 口径收齐了，但这五个工具都没有 `--version`：
要么当未知参数退 2，要么被当成子命令。本单只补 `--version`，只改
`tools/settings.cpp`、`tools/dict.cpp`、`tools/doctor.cpp`、`tools/doctor.h`、`tools/import.cpp`、
`tools/learn_report.cpp`、`tools/learn_report.h`、`CMakeLists.txt`、`VERSION`、`docs/verification/b173.md`。

## 已核实事实

以下均在 `origin/main 590c5dc`（`VERSION=0.3.39`）上核对，并用 `build/` 里的二进制实测（`XDG_CONFIG_HOME` / `XDG_DATA_HOME` 指临时目录）。

- `--version` 全文不存在：`grep -rn -- '--version' tools/*.cpp tools/*.h tools/huixin-theme` 无输出。
- 现状实测（stdout 为空，stderr 打用法或错误，`rc=2`）：
  - `huixin-settings --version` → 打 `用法: huixin-settings <命令>` 退 2；
  - `huixin-dict --version` → 当子命令不认识，打用法退 2；
  - `huixin-doctor --version` → `huixin-doctor: 不认识的选项: --version` 退 2；
  - `huixin-import --version` → `未知参数: --version` 退 2；
  - `huixin-learn-report --version` → `huixin-learn-report: 不认识的选项: --version` 退 2。
- 版本号来源：`CMakeLists.txt:4-6` 读根目录 `VERSION` 进 `HUIXIN_VERSION` / `PROJECT_VERSION`；`:125` 只给插件目标 `huixin` 加了 `HUIXIN_VERSION="${PROJECT_VERSION}"`。
- 五个目标定义：
  - `CMakeLists.txt:149` `huixin-import`（无 `target_compile_definitions`）；
  - `:268` `huixin-settings`（`:272-274` 只有 `HUIXIN_SOURCE_DIR`）；
  - `:278` `huixin-dict`（无 compile_definitions）；
  - `:285` `huixin-learn-report`（无 compile_definitions）；
  - `:300` `huixin-doctor`（`:304-307` 有 `HUIXIN_TYPO_DIR` / `HUIXIN_SOURCE_DIR`）。
- 参数入口：
  - `tools/settings.cpp:4668` `main`，`:4673` 认 `--help`/`-h`，`:4677` 认 `--selftest`；`usage()` 在 `:4470`；
  - `tools/dict.cpp:464` `main`，`:470` `command = argv[1]`，`:478-507` 摘 `--json`/`--path`/`--data-dir`；`usage()` 在 `:28`；
  - `tools/doctor.cpp:10` `main` 直接调 `huixin::doctor::run`，解析在 `tools/doctor.h:78` `parseArgs`，未知选项 `:132`；`helpText()` 在 `:65`；
  - `tools/learn_report.cpp:20` `main` 调 `huixin::learn_report::parseArgs`，解析在 `tools/learn_report.h:261`，未知选项 `:394`；`helpText()` 在 `:240`；
  - `tools/import.cpp:32` `main`，`:34-78` 参数循环，未知参数 `:76`；`printUsage()` 在 `:24`。
- 退出码约定：`huixin-settings` / `huixin-dict` 用法错误 2；`huixin-doctor` 用法错误 2；`huixin-learn-report` 用法错误 2；`huixin-import` 用法错误 2。

## 要做

1. `CMakeLists.txt` 给 `huixin-import` / `huixin-settings` / `huixin-dict` / `huixin-learn-report` / `huixin-doctor` 五个目标都加 `target_compile_definitions(... PRIVATE HUIXIN_VERSION="${PROJECT_VERSION}")`（已有 `target_compile_definitions` 的往里加一条，别覆盖原有宏）。`VERSION` 第三位 +1（现 `0.3.39` → `0.3.40`）。
2. 五个工具都认 `--version`：
   - 在各自 `main` 一开始、解析其它参数之前，扫描 `argv[1..]` 里是否有精确等于 `--version` 的参数；
   - 有就向 stdout 打一行 `<工具名> <HUIXIN_VERSION>\n` 并 `return 0`；工具名依次为 `huixin-settings`、`huixin-dict`、`huixin-doctor`、`huixin-import`、`huixin-learn-report`（与实际可执行文件同名）；
   - 不读环境变量、不读配置、不读数据根、不建目录、不写盘，即使同时带了其它参数或非法参数也优先返回 0；
   - 没带 `--version` 时，现有参数解析、输出、退出码、写盘逐字节不变。
3. 五个工具的用法文本各补一行 `--version`（位置紧跟 `-h, --help` 或等价的帮助行；措辞写「打版本号」即可，别出现工具名以外的乱七八糟字样）。
4. 只改上述 9 个文件（外加新建 `docs/verification/b173.md`）。
5. 不要在 `tools/huixin-theme`、探针工具、其它子命令里顺手加 `--version`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、其它 `tools/*`（除第 4 条列出的文件）、其它 `docs/*`、`.github/`、`scripts/`。
- 不改任何现有子命令的行为、JSON 口径与退出码。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：夹具放 `mktemp -d` 临时目录，贴输出时把 `$HOME` 开头的路径改写成 `~` 并注明已脱敏。

## 交付物

- 上述五个工具与 `CMakeLists.txt` 的改动、`VERSION` 升到 `0.3.40`。
- `docs/verification/b173.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `cat VERSION` 与五个工具 `--version` 的原始输出（带 `rc=`），以及 `<子命令> --version` 各一条（如 `./build/huixin-settings list --version`、`./build/huixin-dict list --version`）；
  - 不建目录证明：`XDG_CONFIG_HOME=$tmp/c XDG_DATA_HOME=$tmp/d ./build/huixin-settings --version; ls -la $tmp` 显示 `c`/`d` 未被创建；
  - 回归：`./build/huixin-settings --selftest | tail -1`、五个工具 `--help` 的 `rc=`、未知参数仍 `rc=2` 各一条；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_0.3.40_amd64.deb` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b173.md` 骨架，第 10 次之前改过 `CMakeLists.txt` 并完成至少一个工具的 `--version`。
禁止仓库外一次性脚本（夹具用 `mktemp -d` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b173.md` 骨架**（节标题 + 口径写满），再动代码。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
