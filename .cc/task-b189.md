# 任务：huixin-sync bundle/unbundle——整份学习数据一把搬（task-b189，Closes #941）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

b187/b188 做出了 `huixin-sync` 的 `code`/`pack`/`pull`，但只搬 `learning/weights.tsv` 一份权重。
换机或重装时用户要搬的是整个数据根：学习权重、用户词库 `userdict.txt`、用户敲错表
`learning/typos.tsv`。本单加 `bundle`/`unbundle`，三份数据一个文件、一个配对码、一次校验导入。
不改已有子命令的输出与退出码，不碰引擎、不做网络。

## 已核实事实

均在 `origin/main 28f7cc8`（`VERSION=0.3.54`，`./build/huixin-sync --version` 输出 `huixin-sync 0.3.54`）上确认：

- `tools/sync.cpp` 全文 777 行：`:34` `constexpr const char *kWeightsHeader = "# huixin-weights v1";`；
  `:37` `void usage(std::ostream &out)`；`:182` `loadExport(file, raw, body, reason)`（`:210` 只认 `kWeightsHeader`，
  坏头行返回 `LoadStatus::BadHeader`）；`:227` `digestOf(raw)`（整份原始字节 SHA-256，前 4 字节大端对 1000000 取模得 6 位配对码）；
  `:246` `isSixDigits`；`:258` `runCode`；`:278` `runPull`（`:311` `GlobalLearner learner(config)`，`:316` `learner.load(body)`）；
  `:323` `countDataLines`；`:341` `runPack`（`:357` 先写 `<文件>.tmp`，`:376` `rename`，失败删 `.tmp`）；`:476` `selftest`；
  `:669` `main`（子命令分派 `code`/`pull`/`pack`）。
- `tools/sync.cpp` 自检现有 7 条，末行 `total=7 pass=7 fail=0`；fixtures 在 `work` 临时目录，
  `:493` `dataRoot = work + "/data-root"`，第 4 条 pull 之后该根里已有 `learning/weights.tsv` 两条（`nihao`/`shijie`）。
- `runPull` 目前的合并语义：`out << "added=" << stats.added << " merged=" << stats.merged << " bad=" << stats.bad`；
  空根导入 2 条好行 + 1 条坏行实测 `added=2 merged=0 bad=1`。`unbundle` 的权重段直接复用同一段代码/函数。
- 数据根下的另外两份数据路径（只读确认，不要改它们）：
  - `src/core/user_dict.cpp:77` 默认路径 `<数据根>/userdict.txt`；格式 `词<TAB>拼音`，`#` 注释与空行不算条目（`src/core/user_dict.h`）。
  - `src/core/correction.cpp:1428` 用户敲错表 `<数据根>/learning/typos.tsv`。
- `data/typos.tsv` 与用户表都是制表符分隔文本；合并去重按整行字节比较即可，不解析字段。
- `scripts/check-cli-selftest.sh:62-72` 的 `tools=(` 9 个工具含 `huixin-sync`，只校验自检末行形状 `^total=([0-9]+) pass=([0-9]+) fail=0$`，
  所以自检 7→11 不用改冒烟脚本，项数仍是 `total=36 pass=36 fail=0`。
- `scripts/check-deb.sh` 末行现为 `total=39 pass=39 fail=0`，可执行清单已含 `huixin-sync`，本单不改。
- CI `version-bump` 只在 `src/|data/|assets/icons/png/|CMakeLists.txt` 改动时强制 VERSION，但本仓库惯例是每包第三位 +1；
  本单只动 `tools/sync.cpp`，仍按惯例抬 `VERSION`（见「要做」第 5 条）。
- `docs` 路径脱敏：只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`，临时目录写 `/tmp/...` 或脱敏成 `~/...`。

## 要做

1. 包头与常量：新增 `constexpr const char *kBundleHeader = "# huixin-bundle v1";` 与三段段名
   `## weights`、`## userdict`、`## typos`（固定这个顺序）。格式：
   ```
   # huixin-bundle v1
   ## weights
   <GlobalLearner::dump() 的行，原样>
   ## userdict
   <userdict.txt 的行，原样>
   ## typos
   <learning/typos.tsv 的行，原样>
   ```
   段体逐行原样写；段体非空且末尾不是 `\n` 就补一个 `\n`；空段不写空行，紧跟下一个段头（或文件尾）。
   配对码/SHA-256 仍用 `digestOf()` 对整份原始字节算，不另写哈希。
2. `bundle <文件> [--data-dir <根>]`（`main` 里加分支，参数解析照 `pack` 的两种写法 `--data-dir X` / `--data-dir=X`）：
   - 根取 `--data-dir`，缺省 `huixin::platform::dataDir()`；为空或 `GlobalLearner` 打不开 → stderr、退 1；
   - 三份数据：权重 `learner.dump()`；`userdict.txt` 与 `learning/typos.tsv` 不存在按空串算（不报错），
     存在但读不了按退 1；
   - 写 `<文件>.tmp` 再 rename，失败删 `.tmp`、stderr 非空、退 1（与 `runPack` 同口径，可抽公共函数）；
   - 成功后把刚写出的文件读回，stdout 一行
     `code=<6位> sha256=<64位> bytes=<字节数> entries=<总非空数据行> weights=<n> userdict=<n> typos=<n>`
     （四个 n 是该段非空行数，`entries` 是三段之和），退 0；
   - 缺文件参数、多文件参数、未知开关、目标以 `-` 开头 → 退 2、stdout 空、stderr 非空。
3. `unbundle <文件> --code <6位> [--data-dir <根>]`：
   - 先按 bundle 头行校验（认 `kBundleHeader`，去 BOM、容忍行尾 `\r`，与 `loadExport` 同口径；坏头行退 2、stdout 空）；
   - 整份原始字节算 `digestOf()`，配对码不等 → stderr `配对码不匹配`、退 3，目标根逐字节零写入；
   - 通过后才写：权重段交 `GlobalLearner::load()`（复用 `runPull` 的同一段代码，别复制第二份合并逻辑），
     `userdict` 段追加进 `<根>/userdict.txt`、`typos` 段追加进 `<根>/learning/typos.tsv`：
     按整行去重（目标里已有的行跳过；非空且不以 `#` 开头的行才算要写的条目；注释/空行不入包也不追加）；
     目标文件不存在就创建（含 `learning/` 目录），存在且末尾不是 `\n` 时先补一个换行再追加；
     写失败退 1、stderr 非空；
   - 成功一行 `weights_added=<n> weights_merged=<n> weights_bad=<n> userdict_added=<n> typos_added=<n>`，退 0。
4. `code` 子命令对 bundle 也能算：`loadExport` 增加「接受的头行集合」参数（或等价做法），
   `code` 认 `kWeightsHeader` 与 `kBundleHeader`；`pull` 仍只认 `kWeightsHeader`（bundle 文件喂给 `pull` 退 2，行为不变）。
   `usage()` 补 `bundle` / `unbundle` 两行说明；其余既有文案与退出码不动。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读，现基线 `0.3.54` → `0.3.55`；若已被别单抬高就取现读 +1）。
6. `--selftest` 由 7 条加到 11 条（`total=11 pass=11 fail=0`），新 4 条自己建夹具（在 `work` 下写
   `data-root/userdict.txt` 与 `data-root/learning/typos.tsv`，别改第 1–7 条既有断言）：
   - ⑧ `bundle` 到临时文件：rc=0、stderr 空、文件首行 `# huixin-bundle v1`、行里
     `weights=2`（第 4 条已导入两条）、`userdict=1`、`typos=1`、`entries=4`，且对同一文件跑 `runCode()`
     得到的 `code=`/`sha256=`/`bytes=` 与 `bundle` 输出逐字相同；
   - ⑨ `unbundle` 进一个空根（`--code` 用 ⑧ 的码）：rc=0、输出 `weights_added=2 … userdict_added=1 typos_added=1`，
     三份目标文件都含预期行（权重 `nihao`/`shijie`、userdict 夹具行、typos 夹具行）；
   - ⑩ 对同一根再 `unbundle` 一次：rc=0、`weights_added=0`、`userdict_added=0`、`typos_added=0`，
     且三份目标文件字节不变（`readAll` 前后相同）；
   - ⑪ 错码 `unbundle`：rc=3、stdout 空、stderr 含 `配对码不匹配`，目标根快照（`snapshotRoot`）前后完全相同。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`tools/settings.cpp`、`tools/import_core.*`、`scripts/`；
  不建 socket、不调网络接口、不引新依赖。
- 不改 `code`/`pack`/`pull` 既有输出格式与退出码；不改 `--selftest` 第 1–7 条断言。
- 不跑 `fcitx5`/`dpkg`/`apt`/`systemctl`；只读写临时目录，不碰 `~/.local/share/huixin`、`~/.config/huixin`、`~/.config/fcitx5`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs` 里不出现 `/home/<用户>/.xxx` 家目录绝对路径
  （命令写 `$HOME/...`，输出脱敏成 `~/...`）。

## 交付物

- `tools/sync.cpp`：`kBundleHeader`、`bundle`/`unbundle`、`code` 认双头、`usage` 两行、自检 7→11。
- `VERSION`：第三位 +1（现读 +1）。
- `docs/verification/b189.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./build/huixin-sync --selftest` 全文（含 11 条 PASS 与末行 `total=11 pass=11 fail=0`）；
  - `./build/huixin-sync --help` 全文；
  - `./scripts/check-cli-selftest.sh` 末行；
  - `./scripts/build.sh --deb` 末尾几行、`./scripts/check-deb.sh build/huixin-ime_*.deb` 末行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对「验收」四点（写清每条对应上面的哪段输出）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 6 次。第 3 次 Bash 之前先写出 `docs/verification/b189.md` 骨架（标题 + §3/§4 节标题 + 口径），
第 8 次 Bash 之前 `tools/sync.cpp` 里必须有第一处改动。先实现并跑通 `--selftest`，再补 deb/冒烟证据。

**第 10 分钟前先建 `docs/verification/b189.md` 骨架**（节标题 + 口径写满），
再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
