# 任务：huixin-sync pack：一步导出权重并给出配对码（task-b188，Closes #938）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

b187 把离线一半做成了 `huixin-sync code` / `pull`。真要用一次同步，用户还得先
`huixin-settings learn export <文件>` 再 `huixin-sync code <文件>`，两步三命令。
本单给 `huixin-sync` 加 `pack`：直接从数据根写出与 `learn export` 同格式的导出文件，同一行给出配对码、
SHA-256、字节数与条目数。不改导出格式，不改 `code`/`pull` 的哈希口径，不碰引擎与输入法进程。

## 已核实事实

均在 `origin/main 0eac45c`（`VERSION=0.3.53`，`./build/huixin-sync --version` 输出 `huixin-sync 0.3.53`）上确认：

- `tools/sync.cpp:34` `constexpr const char *kWeightsHeader = "# huixin-weights v1";`；
  `:36` `void usage(std::ostream &out)`；`:179` `loadExport()`；`:224` `digestOf(const std::string&)`（返回 `sha256` 与 `code`）；
  `:243` `isSixDigits()`；`:255` `runCode()`；`:275` `runPull()`；`:392` `selftest()`；`:527` `int main`，
  `:546` `if (command == "code")` 分支、`:553` `if (command == "pull")` 分支。全文 601 行。
- `tools/sync.cpp` 的 `pull` 参数解析支持 `--data-dir <目录>` 与 `--data-dir=<目录>` 两种写法（`:572` 起）；`pack` 照同一写法。
- `tools/settings.cpp:1299` `learnExport`：构造 `GlobalLearner(LearnConfig{dir=root, enabled=true})`，
  `:1309` `const std::string body = learner.dump();`，`:1319` 写 `kWeightsHeader << '\n' << body`，先写 `<文件>.tmp` 再 `rename`；
  写失败/改名失败会删 `.tmp`；`:1280` `countDataLines()` 数非空行得 `entries=`。`dump()` 只返回数据行，**不含头行**。
- 实测口径（当前 main 上的 `huixin-sync`）：2 条权重的导出文件（含头行，无坏行）`pull` 进空根输出
  `added=2 merged=0 bad=0`、rc=0；`--selftest` 现有 `total=5 pass=5 fail=0`，其中第 ④ 条跑完后
  `dataRoot`（`<工作目录>/data-root`）里已有 `nihao`/`shijie` 两条。
- `src/core/global_learner.h:23` `struct LearnConfig`（`dir` = 数据根），`:209` `std::string dump() const`。
- `scripts/check-cli-selftest.sh:62` `tools=(` 现有 9 个工具（`:71` `huixin-sync`），`--selftest` 只校验末行形状
  `^total=([0-9]+) pass=([0-9]+) fail=0$`（不写死总数），所以自检 5→7 不用改冒烟脚本，项数仍是 `total=36 pass=36 fail=0`。
- `scripts/check-deb.sh` 可执行清单已含 `huixin-sync`，本单不改；解包校验末行现在 `total=39 pass=39 fail=0`。
- `docs` 路径脱敏：只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`，临时目录写 `/tmp/...` 或脱敏成 `~/...`。

## 要做

1. `huixin-sync pack <导出文件> [--data-dir <根>]`（加在 `main` 的 `pull` 分支之后、同口径解析）：
   - 数据根 = `--data-dir` 优先，缺省 `huixin::platform::dataDir()`；根为空串、或 `GlobalLearner` 打不开 → stderr 说明，退 1；
   - 文件内容 = `# huixin-weights v1` + `\n` + `GlobalLearner::dump()`，先写 `<文件>.tmp` 再 rename；
     写失败或改名失败 → 删 `.tmp`、stderr 说明、退 1（不留下半截目标文件）；
   - 写成功后把**刚写出的文件原始字节**（`loadExport` 读回或直接对写入字节用同一函数）交给 `digestOf()`，
     stdout 一行 `code=<6位> sha256=<64位小写hex> bytes=<字节数> entries=<非空数据行数>`，退 0；
   - 目标路径为空串、以 `-` 开头、缺文件参数、多个文件参数、未知开关 → 退 2、stdout 空、stderr 非空（与 `code`/`pull` 同口径）。
2. `usage()` 增补 `pack` 说明行；`--help` 仍在 stdout、首行 `用法: `、含 `退出码: 0 成功，1 读写失败，2 用法错误或头行不对，3 配对码不匹配`。
3. 不改 `code`/`pull` 的输出与退出码；`loadExport`/`digestOf` 是唯一口径，别复制第二份哈希实现。
4. `--selftest` 增两条断言（`total=5` → `total=7`）：
   - ⑥ `pack` 到临时文件：rc=0、头行 `# huixin-weights v1`、`entries=2`（从 fixtures 的 `dataRoot` 打包），
     且 `pack` 输出里的 `code=`/`sha256=`/`bytes=` 与对同一文件跑 `runCode()` 的输出逐字相同；
     再把该文件 `pull` 进另一个空根 → rc=0 且输出 `added=2 merged=0 bad=0`；
   - ⑦ 打包失败：目标路径是已存在的目录（写不进）→ rc=1、stderr 非空，且不存在 `<目标>.tmp` 残留。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读，现基线 `0.3.53` → `0.3.54`；若已被别单抬高就取现读 +1）。

## 不许

- 不改 `src/`、`data/`、`tools/settings.cpp`、`tools/import_core.*`；不建 socket、不调网络；不引新依赖；
- 不跑 `fcitx5`/`dpkg`/`apt`/`systemctl`；只读写临时目录，不碰 `~/.local/share/huixin`、`~/.config/huixin`、`~/.config/fcitx5`；
- 不提交、不推送、不开 PR（调度器做）；文档、注释、提交信息不出现代理/IDE 工具名；
- `docs` 里不出现 `/home/<用户>/.xxx` 家目录绝对路径（命令写 `$HOME/...`，输出脱敏成 `~/...`）。

## 交付物

- `tools/sync.cpp`（`pack` 子命令 + `usage()` + 自检 5→7）、`VERSION`、`docs/verification/b188.md`。
- `docs/verification/b188.md` 的 `## 3. 原始输出`（PR 正文自动摘这一节）必须包含：
  - `./build/huixin-sync --selftest` 全文（末行 `total=7 pass=7 fail=0`）；
  - `./build/huixin-sync --help` 原文；
  - 临时根真跑：`pack` 的整行输出、`head -2 <导出文件>`、`code <导出文件>` 整行（三行的 `code=`/`sha256=`/`bytes=` 逐字相同）；
  - `pack` 到不存在父目录、到已存在目录各一次：rc 与 `find <临时目录> -name '*.tmp'` 的空输出；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `./scripts/build.sh` 末尾 8 行 + `./scripts/build.sh --deb` 出包名 + `bash scripts/check-deb.sh build/huixin-ime_*.deb` 末行 `fail=0`；
  - `docs` 路径扫描无命中（`rc=1`）。
- `## 4. 结论` 逐条对验收点；`## 5. 未覆盖项` 写明真机输入法验收由人做。

## 预算

最多 80 轮，构建最多 6 次。

**第 3 次 Bash 之前先写出 `docs/verification/b188.md` 骨架**（节标题 + 口径写满），第 10 次 Bash 之前改过 `tools/sync.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
