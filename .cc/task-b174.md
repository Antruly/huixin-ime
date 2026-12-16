# 任务：huixin-theme 加 `--version`（task-b174，Closes #893）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

b173 给五个用户态 CLI（huixin-settings / huixin-dict / huixin-doctor / huixin-import /
huixin-learn-report）统一加了 `--version`，输出 `<工具名> <版本>` 并退 0。用户态入口里只剩
`huixin-theme`（bash 脚本，装机路径 `/usr/bin/huixin-theme`）没有 `--version`：
`./tools/huixin-theme --version` 现在走未知参数分支，打 `error=未知参数 --version` 加用法退 2。
本单只补 `--version`，只改 `tools/huixin-theme`、`CMakeLists.txt`、`VERSION`、
`docs/THEME.md`、`docs/verification/b174.md`。

## 已核实事实

以下均在 `origin/main 9121b0c`（`VERSION=0.3.40`）上核对。

- 现状实测（仓库根）：
  - `./tools/huixin-theme --version` → stdout 空，stderr `error=未知参数 --version` 加用法，`rc=2`。
  - `./tools/huixin-theme --json --version` → 同样 `rc=2`（`--json` 先被摘掉，`--version` 落到 `*` 分支）。
  - `./tools/huixin-theme --selftest | tail -1` → `total=25 pass=25 fail=0`。
- 脚本参数处理：`tools/huixin-theme:642` 只认单独 `--selftest`（`:642-650`），
  `:654-660` 把 `--json` 摘到 `json_mode`，`:664` 的 `case` 认 `""`/`list`/`install`/`on`/`off`/`-h|--help|help`，其余落 `*` 退 2。
  `usage()` 在 `:42`。
- 版本号来源：`CMakeLists.txt:4-6` 读根目录 `VERSION` 得 `HUIXIN_VERSION`；
  b173 给五个 C++ 工具塞了 `HUIXIN_VERSION="${PROJECT_VERSION}"` 宏，输出形如 `huixin-settings 0.3.40`。
- `huixin-theme` 安装：`CMakeLists.txt:506-507` `install(PROGRAMS tools/huixin-theme DESTINATION ${CMAKE_INSTALL_BINDIR})`，
  安装的是脚本原文；目前 `VERSION` 文件本身**没有**被装进 `${CMAKE_INSTALL_DATADIR}/huixin`。
- 脚本路径约定：安装后没有仓库 `VERSION` 可读，所以版本不能只靠相对路径读仓库文件。

## 要做

1. 版本来源与安装：
   - `CMakeLists.txt` 增加 `configure_file(tools/huixin-theme "${CMAKE_CURRENT_BINARY_DIR}/huixin-theme" @ONLY)`，
     并把 `:506` 的安装改成安装生成出来的 `${CMAKE_CURRENT_BINARY_DIR}/huixin-theme`（目标名与权限不变）。
   - `tools/huixin-theme` 里放一个占位赋值（例如 `built_version='@HUIXIN_VERSION@'`）。
   - 脚本取版本的顺序：占位已被替换（不含 `@`）就用它（装机与 `./build/huixin-theme` 都走这条）；
     否则读脚本所在目录的上一级 `VERSION`（仓库内 `./tools/huixin-theme` 走这条）；两个都拿不到就报错退 1（不要打空行）。
   - `VERSION` 第三位 +1（现 `0.3.40` → `0.3.41`，因为动了 `CMakeLists.txt`）。
2. `huixin-theme` 认 `--version`：
   - 扫 `argv` 任意位置里精确等于 `--version` 的参数，命中就向 stdout 打一行 `huixin-theme <版本>\n` 并退 0；
   - 优先于 `--json` 与其它子命令/参数（`huixin-theme --json --version`、`huixin-theme list --version` 都打这一行，不是 JSON、不是报错）；
   - 这条路径不读 `classicui.conf`、不读 `theme.prev`、不建任何目录、不写盘；
   - 没带 `--version` 时，现有五个入口（文本 + JSON）、`--selftest`、未知参数退 2 的输出逐字节不变。
3. `usage()` 里补一行 `--version`（措辞「打版本号」）；`docs/THEME.md` 的用法/开关表补 `huixin-theme --version` 一条。
4. `--selftest` 补一条 `--version` 用例（放 `XDG_CONFIG_HOME`/`XDG_DATA_HOME` 指向的空临时目录里跑，断言 stdout 等于 `huixin-theme 0.3.41`、stderr 空、`rc=0`、临时目录里没多出配置文件），总数从 25 变 26。
5. 只改 `tools/huixin-theme`、`CMakeLists.txt`、`VERSION`、`docs/THEME.md`，新建 `docs/verification/b174.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、其它 `tools/*`、其它 `docs/*`、`.github/`、`scripts/`。
- 不改任何现有子命令的行为、JSON 口径与退出码；`--selftest` 只加用例，不改旧用例。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：夹具放 `mktemp -d` 临时目录，贴输出时把 `$HOME` 开头的路径改写成 `~` 并注明已脱敏。

## 交付物

- 上述 4 个文件改动、`VERSION` 升到 `0.3.41`。
- `docs/verification/b174.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `cat VERSION`、`./tools/huixin-theme --version`、`./build/huixin-theme --version` 三者的原始输出（带 `rc=`、`[stderr]` 行）；
  - `--json --version` 与 `list --version` 各一条，证明仍是一行 `huixin-theme 0.3.41`；
  - 不建目录/不写盘证明：`tmp=$(mktemp -d); XDG_CONFIG_HOME=$tmp/c XDG_DATA_HOME=$tmp/d ./build/huixin-theme --version; ls -la "$tmp"` 显示 `c`/`d` 未被创建；
  - 装机模拟：`./build/huixin-theme` 由 `configure_file` 生成，用 `grep -n 'built_version' build/huixin-theme` 展示占位已被替换，再跑 `./build/huixin-theme --version` 证装机路径输出正确；
  - 回归：`./tools/huixin-theme --selftest | tail -1`（`total=26 pass=26 fail=0`）、`./build/huixin-theme --selftest | tail -1`，
    以及 `./build/huixin-theme --json`、`./build/huixin-theme --help`、未知参数仍 `rc=2` 各一条；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_0.3.41_amd64.deb` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b174.md` 骨架，第 10 次之前改过 `tools/huixin-theme` 与 `CMakeLists.txt`。
禁止仓库外一次性脚本（夹具用 `mktemp -d` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b174.md` 骨架**（节标题 + 口径写满），再动代码。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
