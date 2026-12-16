# 任务：学习同步配对码与校验拉取（task-b187，Closes #933）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

M14 第一条是「b98 学习数据局域网同步（手动配对码）」。传输层要等跨平台网络抽象，先把离线这一半做掉：
配对码认「同一个包」+ 独立命令验包后导入。`huixin-settings learn export` 写出的头行是 `# huixin-weights v1`，
`learn import` 只认头行、不看来源，任何人拿到文件都能直接塞进来。本单新增 `huixin-sync` 补配对码与隔离校验，
不改引擎、不碰输入法进程。

## 已核实事实

均在 `origin/main 9c4a874`（`VERSION=0.3.51`）上确认：

- 导出头行常量在 `tools/settings.cpp:956`：`constexpr const char *kWeightsHeader = "# huixin-weights v1";`。
- `tools/settings.cpp:1299` `learnExport`：写 `<文件>.tmp` 再 rename，内容 = 头行 + `learner.dump()`。
- `tools/settings.cpp:1351` `learnImport`：读全文 → 去 UTF-8 BOM → 首行与头行不等退 **2**（盘上一字节不动）；
  文件不存在/读不了退 **1**；调 `learner.load(body)` 后输出 `added=<n> merged=<n> bad=<n>`（`--json` 时为单行 JSON）。
- `src/core/global_learner.h:23-23` `struct LearnConfig`（`dir` = 数据根，权重落 `<dir>/learning/weights.tsv`）；
  `:222` `ImportStats load(std::string_view text)`，`:213-215` 三个字段 `added`/`merged`/`bad`。
- `src/core/platform.h:13` `std::string dataDir();`（`huixin_core` 经 `huixin_platform` 传递可用；
  `tools/settings.cpp:865` 用的是 `huixin::importer::defaultDataHome()`，本单用 `platform::dataDir()` 即可）。
- SHA-256 现成实现可抄：`tools/doctor_probe.cpp:41` `class Sha256`（`reset()` / `update(const std::string&)` / `hex()`），
  只依赖标准库；不要 shell 出去调 `sha256sum`。
- 已知向量：空串 `e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855`，
  `abc` → `ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad`。
- `CMakeLists.txt:283-284` 是 `add_executable(huixin-dict tools/dict.cpp)` + `target_link_libraries(huixin-dict PRIVATE huixin_core)`，
  `tools/huixin-dict` 那种写法（`-Wall -Wextra`、`HUIXIN_VERSION` 宏、`install(TARGETS … RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})`）。
- `scripts/check-cli-selftest.sh:62-71` `tools=(…)` 现在是 8 个工具（每工具 4 项：`--version`/`--selftest`/`--help`/未知参数），
  实测 `total=32 pass=32 fail=0`；`--help` 要求 stdout 首行 `用法: ` 且含 `退出码: `，stderr 为空；未知参数要求 rc=2、stdout 空、stderr 非空。
- `scripts/check-deb.sh:110` 起是可执行清单 `for f in huixin-replay …`，每个名字查 `./usr/bin/<name>`。
- `.github/workflows/ci.yml:36` 调 `scripts/check-cli-selftest.sh`。
- `docs` 路径脱敏检查会拦 `/home/<用户>/.xxx` 绝对路径（只放行 `.local/opt/huixin-deps/` 与 `.local/share/qingjian/`）。

## 要做

1. 新文件 `tools/sync.cpp` → 可执行 `huixin-sync`，只链接 `huixin_core`，**不建任何 socket、不调任何网络接口**。
2. `huixin-sync code <导出文件>`：
   - 整份文件字节原样算 SHA-256；取摘要前 4 字节大端为 `uint32`，`% 1000000`，左补 0 成 6 位十进制；
   - 先读文件（去 BOM，行尾 `\r` 按 `learnImport` 同口径容忍），头行不是 `# huixin-weights v1` 退 2（stdout 空、stderr 写原因）；
   - 成功输出一行 `code=<6位> sha256=<64位小写十六进制> bytes=<字节数>`，退 0；文件不存在/读不了退 1。
   - **哈希口径固定为整份文件原始字节**（含头行），`pull` 与 `code` 必须用同一函数，别一处去头行一处不去。
3. `huixin-sync pull <导出文件> --code <6位> [--data-dir <根>]`：
   - `--code` 缺值或不是恰好 6 位数字 → 退 2（用法错误）；文件不存在/读不了退 1；头行不对退 2；
   - 配对码与文件不符 → 退 **3**，stderr 写 `配对码不匹配`，**不建目录、不写任何字节**（写之前先算码，别先 `GlobalLearner` 构造）；
   - 匹配 → 用 `LearnConfig{dir=根}`、`GlobalLearner::load(body)`（body = 头行之后的内容），输出 `added=<n> merged=<n> bad=<n>`，退 0；
   - 数据根 = `--data-dir` 优先，缺省 `huixin::platform::dataDir()`；根为空串退 1。
4. `--version` / `--help` / `--selftest` 与八个用户态 CLI 同口径：
   - `--version` → `huixin-sync <VERSION>` 一行，退 0；
   - `--help`/`-h` → stdout，首行 `用法: huixin-sync <子命令> …`，含
     `退出码: 0 成功，1 读写失败，2 用法错误或头行不对，3 配对码不匹配`；
   - 未知参数/缺子命令 → 退 2、stdout 空、stderr 非空；
   - `--selftest`（临时目录夹具、跑完删；不读不写真实数据根；不依赖 `/tmp` 之外的路径，用 `std::filesystem::temp_directory_path()`）：

     | # | 断言 |
     |---|---|
     | 1 | SHA-256 空串与 `abc` 两个已知向量逐字相同 |
     | 2 | 同一文件两次 `code` 输出相同，`code=` 后恰 6 位数字 |
     | 3 | 错码 `pull` 退 3，且目标根下 `learning/` 目录不存在（零写入） |
     | 4 | 正码 `pull` 退 0，输出 `added=`/`merged=`/`bad=` 与夹具一致（夹具里放 1 行坏数据，期望 `bad=1`），落盘 `weights.tsv` 含预期 `pattern\ttarget` 行 |
     | 5 | 头行不是 `# huixin-weights v1` 的文件：`code` 退 2、`pull` 退 2，目标根字节不变 |

     汇总行 `total=5 pass=5 fail=0`，末行输出、无 `FAIL` 行。
5. `CMakeLists.txt`：在 `huixin-dict` 块附近加 `huixin-sync`（`add_executable` + `target_link_libraries(... PRIVATE huixin_core)`
   + `target_compile_options(... PRIVATE -Wall -Wextra)` + `target_compile_definitions(... HUIXIN_VERSION="${PROJECT_VERSION}")`
   + `install(TARGETS huixin-sync RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})`）。
6. `scripts/check-cli-selftest.sh`：`tools=(` 数组追加 `huixin-sync`（同步改文件头注释与 `usage()` 里的工具个数说明），项数 32→36。
7. `scripts/check-deb.sh`：`:110` 的可执行清单追加 `huixin-sync`。
8. `VERSION` 第三位 +1（开工 `cat VERSION` 现读，本单基线 0.3.51 → 0.3.52；若已被别单抬高就取现读 +1）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`（本单单工具 + 脚本）、不改 `data/`、不改 `tools/settings.cpp` 与 `tools/import_core.*`。
- 不碰 `~/.local/share/huixin`、`~/.config/huixin`、`~/.config/fcitx5`；不跑 `fcitx5`、`dpkg -i`、`apt`、`systemctl`。
- 不引入新依赖（不链接 Qt/curl/libuv，不加 CMake `find_package`）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不出现家目录绝对路径（命令写 `$HOME/…`，输出脱敏成 `~/…`）。

## 交付物

- `tools/sync.cpp`、`CMakeLists.txt`（新增 target）、`scripts/check-cli-selftest.sh`、`scripts/check-deb.sh`、`VERSION`。
- `docs/verification/b187.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./build/huixin-sync --selftest` 全文（末行 `total=5 pass=5 fail=0`）；
  - `./build/huixin-sync --version` / `--help` 原文；
  - 临时目录真跑的 `code`、错码 `pull`（rc 与前后文件清单）、正码 `pull` 原始输出；
  - `bash scripts/check-cli-selftest.sh` 末行（`total=36 pass=36 fail=0`）；
  - `./scripts/build.sh --deb` 出包名 + `bash scripts/check-deb.sh build/huixin-ime_*.deb` 末行（`fail=0`）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点（含「零网络调用」怎么核的）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 80 轮，构建最多 6 次。

**第 3 次 Bash 之前先写出 `docs/verification/b187.md` 骨架**（节标题 + 口径写满），第 10 次 Bash 之前改过 `tools/sync.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，
收尾必须给真实输出，不许只写「自动项全过」。
