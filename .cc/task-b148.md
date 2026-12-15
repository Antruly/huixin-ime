# 任务：huixin-probe 加 `--data-dir`，冻结数据根不用再借 `XDG_DATA_HOME`（task-b148，Closes #815）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

b147（PR #814）给 `huixin-replay` 加了 `--data-dir`，冻结数据根不用再借 `XDG_DATA_HOME`。
最常用的落位检查工具 `huixin-probe --keys` 还没跟上：它只认默认数据根，
`--weights-table` 又只管 replay 那套学习权重，不管 `PinyinCore` 读权重/ngram 的根。
本单只动 `tools/probe.cpp`，加同名开关，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 65f2f89`（`VERSION=0.3.39`）上复现。

- `tools/probe.cpp:417` 是默认构造：`huixin::PinyinCore core;`，没有参数；
  `tools/probe.cpp:27-29` 退出码常量 `kExitOk=0` / `kExitFail=1` / `kExitUnavailable=3`。
- `src/core/pinyin_core.h:107`：`explicit PinyinCore(const std::string &dataRoot = {});`，
  注释 `:105-106`「dataRoot 非空时用它当数据根目录；为空时按 XDG_DATA_HOME / HOME 取的用户数据目录」。
- `src/core/pinyin_core.cpp:1366-1369` 用 `dataRoot_` 定 `userdict.txt`；`:1446` / `:1468` 是
  `dataRoot_.empty() ? platform::dataDir() : dataRoot_`，读 `learning/ngram.tsv` 与 `learning/weights.tsv`。
- `tools/probe.cpp:378-406` 是参数扫描循环：只认 `--global-lookup`、`--weights-table`（含 `=` 形式）、
  `--prof`，其余都进 `args`；`:410-414` 要求 `args.size() == 2`，否则 `usage()` 退 `kExitFail`。
  `usage()` 在 `:365-375`。
- 现状实测（会红）：

  ```text
  $ ./build/huixin-probe --keys wrzs --data-dir /tmp/x >/dev/null 2>/tmp/err.txt; echo rc=$?
  rc=1
  $ head -1 /tmp/err.txt
  用法: huixin-probe --keys <串> | --segments <串>[:切法数] | --cases <tsv> | --dict-lookup <词>[,<词>...]
  ```

- 同名开关的先例在 `tools/replay.cpp`：字段 `:496-497` `std::string dataDir;`；解析 `:3345-3355`
  （`--data-dir` / `--data-dir=`，空值打用法退 2）；目录校验 `:3510-3518`
  （不存在或非目录打 `数据目录不存在: <dir>` 退 2）；用法行 `:534`。
- 默认数据根上 `--keys wrzs` 首条是 `无人值守`（本机 `~/.local/share/huixin/learning/weights.tsv` 有该词），
  冻结根夹具可放 2–3 行 `learning/weights.tsv`（列：`keys text weight count total first last source flag`）。
- 版本说明：本单只动 `tools/probe.cpp` 与 `docs/verification/b148.md`，不是
  `src/`/`data/`/`CMakeLists.txt`，按 `docs/VERSIONING.md` 不升 `VERSION`。

## 要做

1. `tools/probe.cpp` 的 `main()` 参数循环加 `--data-dir <目录>` 与 `--data-dir=<目录>`：
   存进局部 `std::string dataDir`。空值 / 缺值 / `--data-dir=` 空串：`usage()` 后返回 `kExitFail`。
2. 给了 `dataDir` 时校验：`std::filesystem::exists` 且 `is_directory`（照 `tools/replay.cpp:3510-3518`
   的写法），不过就 `std::cerr << "数据目录不存在: " << dataDir << '\n'` 后返回 `kExitFail`。
3. `:417` 改成 `huixin::PinyinCore core(dataDir);`。四种模式（`--keys` / `--segments` / `--cases` /
   `--dict-lookup`）都已经收 `core` 引用，不要再传别的参数；不改 `runKeys` 等函数签名。
4. `usage()` 加一行 `--data-dir` 说明（与 `--weights-table` 并列，注明「缺省用默认数据目录」）。
5. `--weights-table` 的语义、只对 `--keys` 生效的校验、和 `--global-lookup` 的优先级都保持原样；
   `--data-dir` 与它可同时给，互不排斥。
6. 只动 `tools/probe.cpp` 与 `docs/verification/b148.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*` 文件。
- 不改任何模式的输出字段、排序与退出码；不改 `--weights-table` 的读取路径。
- 不为了测试碰 `~/.local/share/huixin`、`~/.config/fcitx5/` 或用户真实配置（只读默认根可以）；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径（脱敏写 `~/…`）。

## 交付物

- `tools/probe.cpp` 的改动。
- `docs/verification/b148.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前先 `cp build/huixin-probe build/huixin-probe-before` 留基线，并贴一条会红的原始行
    （改前 `--keys wrzs --data-dir build/b148-root/huixin` 打用法、`rc=1`）；
  - 冻结夹具构造（`build/b148-root/huixin/learning/weights.tsv` 几行）与两组 `sha256sum`：
    `XDG_DATA_HOME=build/b148-root ./build/huixin-probe --keys wrzs | sha256sum` 对照
    `./build/huixin-probe --keys wrzs --data-dir build/b148-root/huixin | sha256sum`，
    以及 `--data-dir=<根>` 形式；再换一个串（如 `nihao`）同样贴一组；
  - 不给 `--data-dir` 时与改前二进制 `cmp`：`env -u XDG_DATA_HOME ./build/huixin-probe-before --keys wrzs`
    对照改动后，输出一致（`cmp` 返回 0 或 `sha256sum` 两行相同）；
  - 四种模式各一条带 `--data-dir` 的原始输出：`--keys`、`--segments`、`--cases`（用仓库 `tests/session/cases.tsv`
    或自备小 tsv）、`--dict-lookup`；
  - 参数错误路径：`--data-dir ''` 的 `rc=` 与用法行、`--data-dir /不存在` 的 `rc=` 与报错行；
  - `./build/huixin-probe --help`（或未知参数）用法段含 `--data-dir` 的 `grep` 输出；
  - `./scripts/build.sh` 末尾 8 行；`./scripts/build.sh --deb` 末行与 `./scripts/check-deb.sh` 末行。
- `## 4. 结论` 一节逐条核对验收点，贴对应行号与数字。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 3 次。**第 10 分钟前先建 `docs/verification/b148.md` 骨架**（节标题 + 口径写满），
再动 `src/`（本轮是 `tools/probe.cpp`）。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，
代码连同分支一起丢。第 3 次 Bash 之前写出文档骨架，第 8 次之前改过 `tools/probe.cpp`。数字边跑边填，收尾必须给真实输出。
