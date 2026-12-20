# 任务：b275——用户敲错表管理 CLI：huixin-typos list/add/remove（task-b275，Closes #1215）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

用户自定义的敲错映射只能手改 `learning/typos.tsv`：`Corrector::reload()` 会先读系统表再读用户表，用户表覆盖同 `from` 的系统条目；但仓库里没有任何工具能新增 / 删除一条映射，写坏了也没有反馈。`huixin-sync` 的快照只备份与合并这份表。本单新增 `huixin-typos` CLI，按 `huixin-dict` 的子命令风格管理用户敲错表，不改引擎行为。

## 已核实事实

- 开工先 `cat VERSION` 现读（`origin/main` 上是 `0.4.2`，本单开工时可能已被前一单抬到 `0.4.3`），**在其基础上第三位 +1**，不要照抄任何示例号。
- 敲错表行格式与解析：`src/core/correction.cpp:91-101` `isLetters()` 只收非空 `a–z`；`:104-121` `parseTypoLine()` 先去掉行尾 `\r` 与空格，空行与 `#` 开头跳过，按第一个 `\t` 切成 `from` / `to`，两列都过 `isLetters()` 才算合法行（`to` 里再有 `\t` 也不合法）。
- 加载：`src/core/correction.cpp:1023-1029` `typos_.clear()` 后 `loadTypoFile(systemPath, typos_)` 再 `loadTypoFile(userPath, typos_)`（`:121-134`），后者同 `from` 覆盖前者；系统表 `data/typos.tsv` 45 行（含 3 行 `#` 注释）。
- 用户表路径：`src/core/correction.cpp:1423-1429` `defaultUserTyposPath()` = `platform::dataDir() + "/learning/typos.tsv"`；默认数据根 `$XDG_DATA_HOME/huixin`（未设时 `~/.local/share/huixin`）。
- 表生效点：`Corrector::shouldRepair()`（`src/core/correction.cpp:1108-1122`）对显式表条目「多短都信」；`variants()`（`:1123-1135`）先查整个 `typos_`，命中即返回 `CorrectionRule::Typo`（优先级高于「合法拼音不动」）。
- 实测基线（`origin/main 9c43093`，本机 0.4.2 上自建的干净构建，`XDG_DATA_HOME=<空目录>`）：
  - `./build/huixin-probe --keys nihoa` 首行 `0\tnihoa\tcorrection=false\trule=mixed\tsource=nihoa`；
  - 在 `<数据根>/learning/typos.tsv` 写入 `nihoa\tnihao`（数据根 = `$XDG_DATA_HOME/huixin`）后首行变成 `0\t你好\tcorrection=true\trule=segment\tsource=nihao`。
  所以端到端判据可以写死为「加前首条 `nihoa` / `correction=false`，加后首条 `你好` / `correction=true`，删后回到 `nihoa`」。
- 现有 CLI 基线与约定：
  - `tools/dict.cpp` 的 `huixin-dict`：子命令 `add / list / remove / export / import`，选项 `--path <文件>`、`--data-dir <目录>`、`--json`、`--selftest`、`--version`、`--help`，退出码 `0 成功，1 IO 失败，2 用法错误，4 找不到条目`（`--help` 原文可照抄格式）。
  - `CMakeLists.txt:283-289` 是 `huixin-dict` 的 target 样板：`add_executable(...)` + `target_link_libraries(... PRIVATE huixin_core)` + `target_compile_options(... -Wall -Wextra)` + `target_compile_definitions(... HUIXIN_VERSION="${PROJECT_VERSION}")` + `install(TARGETS ... RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})`。
  - `scripts/check-cli-selftest.sh:62-72` 的 `tools=( … )` 现在 9 个工具，末行 `total=36 pass=36 fail=0`（每个工具测 4 项：`--version`、`--selftest`、`--help`、未知参数）。
  - `scripts/check-deb.sh:110-114` 列了 13 个 `usr/bin/*` 二进制（含 `huixin-sync`），当前末行 `total=39 pass=39 fail=0`。

## 要做

1. 新建 `tools/typos.cpp`，实现 `huixin-typos`（链接 `huixin_core`，`HUIXIN_VERSION` 用编译期宏；沿用 `huixin-dict` 的 `runCli` + `--selftest` 结构）：
   - 目标文件：默认 `platform::dataDir() + "/learning/typos.tsv"`；`--data-dir <根>` 等价于 `<根>/learning/typos.tsv`（`--data-dir` 优先于环境变量）。行解析规则必须与 `parseTypoLine()` 一致：去行尾 `\r` 与空格、跳过空行与 `#` 注释、按第一个 `\t` 拆两列、两列都只收非空 `a–z`。**保留注释行、空行、坏行与其它条目的原始字节顺序**。
   - `list [--json]`：文本每行 `from\tto`（文件顺序），末行 `total=<条数> bad=<坏行数>`；`--json` 单行 `{"path":"…","entries":[{"from":"…","to":"…"}],"total":N,"bad":M}`。文件不存在：文本只输出 `total=0 bad=0`、JSON 给空数组，退 0，**不建目录、不写盘**。
   - `add <from> <to> [--json]`：两列任一为空或含 `a–z` 以外字符 → 退 2、stdout 空、stderr 非空、不写盘。同 `from` 同 `to` 已存在 → 不写盘、`changed=0`；同 `from` 不同 `to` → 原地替换该行（保持行位置）；无该 `from` → 追加到文件末尾（原文件末尾没有换行时先补一个 `\n`）。文本输出 `changed=<0|1> from=<from> to=<to>`；`--json` 输出 `{"path":"…","from":"…","to":"…","changed":true|false}`；退 0。首次写时创建 `learning/` 目录。
   - `remove <from> [--json]`：命中（可多行同 `from`）→ 删掉这些行重写，文本 `removed=1 from=<from>`、JSON `{"from":"…","removed":true}`，退 0；未命中 → 不写盘，文本 `removed=0 from=<from>`、JSON `{"from":"…","removed":false}`，**退 4**（对齐 `huixin-dict remove`）。`<from>` 为空 → 退 2。
   - 写盘一律走「同目录临时文件 + rename 覆盖」；失败退 1、原文件不被截断。每次写后目录里不留临时文件。
   - `--selftest`：用临时目录（不碰真实数据根）自检并逐条打印 `PASS …`，末行 `total=N pass=N fail=0`、rc=0。至少覆盖：缺文件 `list` 文本/JSON 且不建目录；`add` 首次创建 `learning/` 并写出一行；同值再 `add` 为 `changed=0` 且字节不变；改值 `add` 原地替换；在含注释、空行、坏行的表上追加/删除后注释与坏行原样保留；`remove` 命中后条目消失、未命中退 4；非法 `from` / `to` 退 2；写后无残留临时文件。
   - `--version`（文本恰为 `huixin-typos <VERSION>` 一行）、`--version --json`（`{"version":"<VERSION>"}`）、`--help`（stdout 首行 `用法: huixin-typos …`，含 `退出码: ` 行，stderr 空）、未知参数退 2 且 stdout 空、stderr 非空——`check-cli-selftest.sh` 的四项会逐条测。
2. 构建与打包注册：`CMakeLists.txt` 按 `huixin-dict` 样板加 `huixin-typos` target 与 `install(TARGETS huixin-typos RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})`。
3. 脚本同步：`scripts/check-cli-selftest.sh` 的 `tools=( … )` 加 `huixin-typos`（文件头注释里的「九个工具」改「十个」）；`scripts/check-deb.sh:110-114` 的二进制清单加 `huixin-typos`。两项脚本都跑，末行都应为 `total=40 pass=40 fail=0`。
4. 端到端：临时数据根下按「已核实事实」里那三段跑 `huixin-probe --keys nihoa`（加前 / 加后 / 删后），贴原始首行；证明 CLI 写的表被引擎真正读到。
5. 回归：`./scripts/build.sh`、`./scripts/build.sh --deb` + `check-deb.sh`、`scripts/check-cli-selftest.sh`、`./build/huixin-probe --selftest` 全过；`git diff --check` 无输出；`VERSION` 第三位 +1。不改 `src/` 引擎与 `data/`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`（`correction.cpp` / `correction.h` 一行都不动）、不改 `data/`、不改其它 CLI 的行为与帮助文案；不新增外部依赖。
- 写坏原文件（先截断再写、直接覆盖未校验的输入）不允许；`list` / `--help` / `--version` / 非法参数都不得建目录或写盘。
- 不碰真机桌面、`~/.config/fcitx5/`；不碰 `fcitx5` / `dpkg` / `apt` / `systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查），临时路径脱敏成 `<tmp>`。

## 交付物

- 新增 `tools/typos.cpp`；改 `CMakeLists.txt`、`scripts/check-cli-selftest.sh`、`scripts/check-deb.sh`、`VERSION`（第三位 +1）。
- `docs/verification/b275.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat` 与 `cat VERSION`；
  - `./build/huixin-typos --selftest` 末 6 行；
  - `./build/huixin-typos list --json`、`add nihoa nihao --json`、改值 `add nihoa nihaoo --json`、`remove nihoa --json`、`remove zzzz --json`（`echo $?` 贴退出码）的原始输出；非法输入 `add NI 你好` 的退出码与 stderr 一行；
  - 含 `#` 注释 + 坏行 + 空行夹具上 `add` 后再 `list` 的完整输出（证明注释/坏行保留）；
  - 端到端三段 `XDG_DATA_HOME=<tmp> ./build/huixin-probe --keys nihoa | head -1`（加前 / 加后 / 删后）；
  - `./scripts/build.sh` 末尾 8 行；`./scripts/build.sh --deb` 出包路径；`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb | tail -1`；`bash scripts/check-cli-selftest.sh | tail -1`；`./build/huixin-probe --selftest | tail -1`；`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b275.md` 骨架**（节标题 + 口径写满），
再写代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
