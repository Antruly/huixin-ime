# 任务：huixin-settings phrase 子命令加 `--path <文件>`（task-b171，Closes #884）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

b155–b170 已把 `huixin-dict` 与 `huixin-settings` 的全部子命令接上 `--json`，只剩 `phrase *` 五个子命令只能用默认配置目录下的 `phrases.txt`，没有 `huixin-dict --path` 那样把表指到任意文件的开关。脚本或测试想在临时短语表上验 add/list/del/export/import，只能改 `XDG_CONFIG_HOME`，或者落到用户真实配置目录。本单补 `phrase --path`，只改 `tools/settings.cpp` 与 `docs/verification/b171.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main`（`f014d1f`，`VERSION=0.3.39`）上核对并实测。

- `tools/settings.cpp:4365-4470` `int runPhrase(int argc, char **argv)`：
  - `:4366-4369` `argc < 3` → `usage(std::cerr)` 退 `kExitUsage`；
  - `:4370-4376` 只允许子命令前有 `--json`（`leadingJson`），`cmdIndex` 指向子命令；
  - `:4380` `const std::string command = argv[cmdIndex];`
  - `:4381` `const std::string path = huixin::defaultPhrasesPath();`，`:4382-4385` 空路径 → stderr `找不到用户配置目录` 退 `kExitFail`；
  - `:4386-4402` `list`：只认 `--json`，其它 `--` 开头 → `未知参数: <arg>` + usage 退 2，多余位置参数 → usage 退 2；
  - `:4404-4433` `add`/`del`：**不允许**前置 `--json`（`:4405-4408` 直接 usage 退 2，既有行为，别改）；后面只认 `--json` 与两个位置参数；
  - `:4435-4462` `export`/`import`：只认 `--json` 与一个位置参数；
  - `:4464-4465` 未知子命令 → usage 退 2。
- `src/core/phrase_table.cpp:40-46` `defaultPhrasesPath()`：`platform::configDir() + "/phrases.txt"`；`src/fcitx5/platform_posix.cpp:58-64` `configDir()` = `XDG_CONFIG_HOME` 或 `~/.config` 再拼 `huixin`。两者任一为空则默认路径为空。
- 先例：`tools/dict.cpp:473-507` 在 `main` 前先摘出 `--path <文件>` / `--path=<文件>` / `--data-dir`（位置任意），再走子命令分派；`:513-520` 路径解析优先级。
- `tools/settings.cpp:4302-4362` `usage()`：`:4309-4313` 是五行 `phrase ...`；`:4359-4361` 是短语表说明两行。
- `tools/settings.cpp:2213` `selftest()`：开头建临时 HOME、`unsetenv("XDG_CONFIG_HOME")`；`:3383-3400` 已有 `invoke` 用 `std::cout.rdbuf`/`std::cerr.rdbuf` 换流捕获；`:4289-4292` 是最后一项 `harness.check("reload/migrate --json", …)`，当前 `harness.check` 共 56 处。`runPhrase` 定义在 `selftest` 之后（`:4365`），自检里要调它需在文件上方加前向声明。
- 现状实测（本机 `build/huixin-settings`，`f014d1f`）：
  - `./build/huixin-settings --selftest | tail -1` → `total=56 pass=56 fail=0`；
  - `XDG_CONFIG_HOME=<临时目录> ./build/huixin-settings phrase add waijian 外检 --json` → `{"key":"waijian","text":"外检","added":1}`，`rc=0`，落在 `<临时目录>/huixin/phrases.txt`；
  - `./build/huixin-settings phrase list --path /tmp/nope` → stderr `未知参数: --path` + usage，`rc=2`，stdout 为空；
  - `./build/huixin-settings phrase add a b --path /tmp/x` → 同上，`rc=2`。

## 要做

1. 改 `runPhrase`：在 `phrase` 之后的任意位置认 `--path <文件>` 与 `--path=<文件>`（子命令之前、之后都行），与 `--json` 的现有位置规则并存：
   - 缺值（`--path` 是最后一个参数）或空值（`--path=`）→ stderr `未知参数: --path` + `usage(std::cerr)`，退 `kExitUsage`，不读写任何文件；
   - 同一命令给多次 `--path` 取最后一个；值照收（相对路径不解析、不校验存在性，写文件时的错误路径与默认路径一致）；
   - `--path` 本身不算位置参数、不占子命令名。
2. 路径选择：显式 `--path` 优先，给了就不再调用 `defaultPhrasesPath()`——`HOME` 与 `XDG_CONFIG_HOME` 都未设时也能工作；没给时保持原样（含空默认路径 → `找不到用户配置目录` 退 1）。`--path` 对五个子命令全部生效。
3. 默认行为逐字节不变：不给 `--path` 时的 stdout/stderr/退出码/落盘路径不变；`--json` 文本两种模式口径不变；未知参数报错文案不变；`add`/`del` 前置 `--json` 仍退 2（`:4405-4408` 那三行别动）。
4. `usage()`：`:4309-4313` 五行改成带 `[--path <文件>]`（如 `  phrase list [--path <文件>] [--json]\n`，其余四行同式）；`:4359` 前加一行
   `phrase 各子命令可加 --path <文件>（缺省用配置目录下的 phrases.txt）；\n`。
5. `--selftest` 加第 56 项（注释 `// 56. phrase --path …`），至少覆盖：
   - `phrase add waijian 外检 --path <临时文件> --json` → `rc=0`、单行 JSON、文件生成；默认 `phrases.txt` 前后字节不变；
   - `phrase list --path <临时文件>` 文本与 `--path=<临时文件>` + `--json`、`--json --path <临时文件>` 两种顺序都通；
   - `phrase del`、`phrase export`（到另一临时文件）、`phrase import` 走 `--path` 往返；
   - `phrase list --path`（缺值）与 `phrase list --path=`（空值）→ `rc=2`、stdout 空、默认短语表未被改动；
   - 把 `HOME`/`XDG_CONFIG_HOME` 暂时清掉后 `phrase list --path <临时文件>` 仍 `rc=0`（`setenv`/`unsetenv` 恢复原值）。
   加完 `--selftest` 应为 `total=57 pass=57 fail=0`。自检只碰临时目录，不写真实配置目录。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/dict.cpp`、其它子命令、`src/`、`CMakeLists.txt`、`VERSION`。
- 不动 `add`/`del` 前置 `--json` 报错与现有未知参数文案。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径（命令写 `$HOME` 或临时目录，输出脱敏成 `~`）。

## 交付物

- `tools/settings.cpp` 上述改动。
- `docs/verification/b171.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-settings --selftest | tail -1`（应 `total=57 pass=57 fail=0`）与新增项的 `PASS` 行；
  - 临时目录下真命令原始输出（含 `rc=`）：`phrase list --path <临时文件> --json`、`phrase add ... --path <临时文件> --json`、`phrase del ... --path=<临时文件> --json`、`phrase export/import --path <临时文件>`、`phrase list --path`、`phrase list --path=`；并 `sha256sum` 证明默认 `phrases.txt` 未变（路径脱敏）；
  - 清空 `HOME`/`XDG_CONFIG_HOME` 后 `phrase list --path <临时文件>` 的原始输出与 `rc=`（用 `env -u HOME -u XDG_CONFIG_HOME`）；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_0.3.39_amd64.deb` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b171.md` 骨架，第 8 次之前改过 `tools/settings.cpp`。
禁止仓库外一次性脚本（测试夹具用 `build/` 或临时目录里的普通命令即可）。

**第 10 分钟前先建 `docs/verification/b171.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
