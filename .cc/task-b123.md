# 任务：学习可视化——`huixin-learn-report` 只读列出被提权的词（b123，Closes #719）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

学习权重只落在 `<数据根>/learning/weights.tsv`，终端里没有只读的查看手段：想知道「哪些词被提权、
来自哪个信号、什么时候学的」只能 `cat` 那个文件自己数。M13 第三单要求把这件事做成一条命令，
出问题时要说得出是哪个 pattern 把候选顶上去的。

## 已核实事实

- `src/core/global_learner.h:68-77`：`LearnedRecord` 已有 `pattern`、`target`、`w`、`nEff`、`sessions`、
  `first`、`last`、`source` 八个字段，报告要的「来源与时间」都在里面，不用新加数据。
- `src/core/global_learner.h:188`：`std::vector<LearnedRecord> listEntries() const;`
  `:191`：`std::vector<LearnedRecord> listSuppressions() const;` 两者都按 `w` 降序。
- `src/core/global_learner.cpp:150-161`：`GlobalLearner(LearnConfig, SystemClock)` 在构造时按
  `<dir>/learning/weights.tsv`（`:155`）与 `<dir>/learning/undo.tsv`（`:156`）定位；
  `config_.enabled == false` 时直接返回、不读盘。
- `src/core/global_learner.cpp:143-148`：`configFromEnv()` 取 `enabledFromEnv()` 与 `platform::dataDir()`
  （`src/core/platform.h:13`）。只读工具要么走它、要么显式给 `dir`，不要另找数据目录。
- `src/core/global_learner.cpp:1447-1470`：`weights.tsv` 每行 9 列、制表符分隔：
  `pattern target w(%.4f) nEff sessions first last source picks`，`first`/`last` 是 ISO 时间串；
  正向表与抑制表拼在同一个文件里（`:1472-1500`），抑制靠 `source` 认，不靠列位置。
  `LearnedRecord` 不含 `picks`，报告按 8 列出（不含 picks），别为此扩结构。
- `src/core/pinyin_core.cpp:1440` 与 `:1462`：`dataRoot_` 为空时同样回落到 `platform::dataDir()`。
- `CMakeLists.txt:278-282`：`huixin-dict` 的写法（`tools/dict.cpp` + 链 `huixin_core` + `-Wall -Wextra`
  + `install(TARGETS ... RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})`）。新工具照这个写。
- 权重文件是制表符分隔的行式文本，解析与排序都在 `global_learner.cpp` 里；报告**不许**自己再解析一遍。
- 现有验收基线（本轮实测，`origin/main = 3bc6400`，`VERSION = 0.3.31`）：
  `huixin-learn-probe`、`huixin-session-probe`、`huixin-config-probe`、`huixin-phrase-probe` 全绿。

## 要做

1. 新建 `tools/learn_report.cpp`，target `huixin-learn-report`，只链 `huixin_core`。
   参数：
   - `--dir <路径>`：换数据根；不给则取运行时的数据目录。
   - `--limit <N>`：最多列几条，默认 20，`0` 表示不限。
   - `--pattern <键串>`：只看该串；支持一个位置参数作为同义写法。
   - `--suppressed`：改列抑制条目（走 `listSuppressions()`）。
   - `--tsv`：无表头装饰的制表符输出，列序 `pattern target w nEff sessions source first last`。
   - 其余未知参数：错误信息写 stderr，退出码 2。
2. 读数据只走 `GlobalLearner`：按 `LearnConfig` 打开（`enabled = true`、`dir = --dir` 或 `dataDir()`），
   调 `listEntries()` / `listSuppressions()`。**不许**自己 `ifstream` 打开 `weights.tsv`。
3. 文件不存在（或目录不可读）：stdout 打一行「没有学习数据：<路径>」，退出码 0，不建目录、不写文件。
   数据根给了但连目录都读不了：stderr 打原因，退出码 3。
4. 人类可读模式的列宽固定、右对齐 `w`（保留 3 位小数）、`nEff`、`sessions`；空表打一行「无条目」。
5. `VERSION` 第三位 +1（开工时自己 `cat VERSION` 现读，不抄本单里的 0.3.31 当结果）。
6. 新建 `tools/learn_report_probe.cpp`，target `huixin-learn-report-probe`，在 `build/` 下造夹具
   （`learning/weights.tsv` 按 9 列格式写 5 条正向 + 1 条抑制，另写一份 `learning/undo.tsv`；
   夹具只放在 `build/` 下，绝不碰用户目录），只调 core 的列表接口与报告格式化函数断言：
   - 首行是权重最大的条目；`--limit 2` 只出 2 条；
   - `--pattern` 只回该串；`--suppressed` 只回抑制条目；
   - `--tsv` 的列数与列序正确（`awk -F'\t'` 能切出 8 列）；
   - 空目录：条目数 0，报告函数不崩、不建文件；
   - 读前读后夹具 `weights.tsv` 内容逐字节相同。
   输出格式沿用现有探针：每行 `PASS\t<名字>\t…`，末尾 `total=N pass=N fail=0|…`，退出码 0/1。
7. `CMakeLists.txt` 补两个 target 与两处 `install(TARGETS ...)`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不写盘、不建目录、不加锁、不动 `weights.tsv` / `undo.tsv`；不改学习、排序、纠错任何逻辑。
- 不改 `src/core/`、`src/fcitx5/`、`data/`、`assets/`、既有探针；不调排序权重、不加网络。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 不新增仓库外一次性脚本；所有数字来自 `./build/*-probe` 与本工具自身的真实输出。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/learn_report.cpp`、`tools/learn_report_probe.cpp`、`CMakeLists.txt` 的两个 target 与 install。
- `VERSION`。
- `docs/verification/b123.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./build/huixin-learn-report-probe` 全量输出；
  - `./build/huixin-learn-report --dir <夹具> --limit 5` 与 `--tsv` 各一份；缺文件目录一份；
  - `sha256sum <夹具>/learning/weights.tsv` 跑前跑后各一行；
  - `./build/huixin-learn-probe`、`huixin-session-probe --cases tests/session/cases.tsv`、
    `huixin-config-probe --cases tests/config/cases.tsv`、`huixin-phrase-probe` 的尾行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 最后一行、`check-deb.sh` 末行。
- `## 4. 结论` 一节逐条核对验收点。
- `## 5. 遗留` 写清没覆盖到的边界（例如 UI 侧不展示、跨机器对比未做）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 5 次。

**第 3 次 Bash 之前先写出 `docs/verification/b123.md` 骨架**（节标题 + 口径写满），第 8 次 Bash 之前
必须已经落地 `tools/learn_report.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
