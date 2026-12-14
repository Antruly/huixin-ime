# huixin-doctor：安装与数据自助诊断（M14 运维）

用户报「输入法没反应 / 候选突然变少 / 学习不生效」时，现在只能让他依次 `cat` 数据根、`ls` 词典路径、跑一堆探针。
本单要一条只读命令把这些一次查完，并给出可执行的下一步。

现状（`origin/main = d186511`，`VERSION = 0.3.32`）：

- 没有 `huixin-doctor`；`huixin-settings learn doctor` 只管学习表冲突/截断四档，不管词典、模型、数据根权限。
- 数据根：`huixin::platform::dataDir()`（`src/core/platform.h:13`），学习表在 `<根>/learning/`：
  `weights.tsv`、`undo.tsv`（`src/core/global_learner.cpp:155-156`）、`ngram.tsv`（`src/core/pinyin_core.cpp:1445`）、`typos.tsv`（`src/core/correction.cpp:1352`）。
- 学习表的读取与统计已有现成接口：`GlobalLearner::listEntries()` / `listSuppressions()`（`src/core/global_learner.h:188/191`），
  构造按 `LearnConfig{enabled=true, dir=…}`（`:150-161`）；**不要自己 `ifstream` 解析 `weights.tsv`**。
- 词典与语言模型路径表：`platform::systemDictionaryPaths()` / `systemModelPaths()`（`src/fcitx5/platform_posix.cpp:117/126`）。
- 构造 `PinyinCore` 后可直接看 `ime()`（`pinyin_core.h:115`）、`wordIndex()`（`:125`）、`charPinyin()`（`:122`），
  用来判断词典是否真的装上了（空词典时 `wordIndex()` 为空）。

## 要做

1. 新建 `tools/doctor.cpp`，target `huixin-doctor`，只链 `huixin_core` 与 `LibIME::Pinyin`。
   参数：`--dir <路径>`（覆盖数据根，默认 `platform::dataDir()`）、`--tsv`（制表符输出 `项\t状态\t值`）、
   `--help`；未知参数写 stderr、退出码 2。
2. 输出六个小节，每节若干行，格式统一 `状态\t项目\t值`（人类可读模式用对齐列，`--tsv` 不补空格）：
   - `根`：数据根路径、是否存在、是否目录、是否可写（`access(W_OK)` 即可，**不要试写文件**）。
   - `学习`：`weights.tsv`、`undo.tsv`、`ngram.tsv`、`typos.tsv` 各自的路径、存在、字节数；
     正向条数、抑制条数走 `GlobalLearner` 列表接口。
   - `词典`：`systemDictionaryPaths()` 逐个列存在性，第一个命中的路径；`systemModelPaths()` 同理。
   - `引擎`：构造 `PinyinCore` 后 `ime()` 是否非空、`wordIndex()` 键数、`charPinyin()` 条目数。
   - `配置`：`<configDir>/fcitx5/conf/huixin.conf` 是否存在与字节数（只报事实，不解析）。
   - `结论`：`ok=N warn=N fail=N`。
3. 退出码：0 全 ok；3 有 warn（缺学习表、缺 typos、配置缺失等不影响使用的项）；4 有 fail
   （数据根不是目录/不可读、词典或模型一个都没有、`PinyinCore` 的 `ime()` 为空）。
4. 只读：不建目录、不写文件、不加锁、不改任何学习数据；工具本身不解析 `weights.tsv`。
5. 新建 `tools/doctor_probe.cpp`，target `huixin-doctor-probe`，夹具只放 `build/` 下（**绝不碰用户目录**）。断言：
   - 空数据根：`学习` 段四项都报缺失、结论含 `fail=0`、退出码 3（warn）；
   - 造 3 条正向 + 1 条抑制的 `weights.tsv`：正向条数 3、抑制条数 1；
   - 造坏行（列数不对）进 `weights.tsv`：仍能报出正向条数，且不崩；
   - `--dir /etc/passwd`（不是目录）：结论含 `fail=1`、退出码 4；
   - `--tsv` 每行 3 列；
   - 读前读后夹具目录 `sha256sum` 与文件清单逐字节相同（没有新建文件、没有改动）；
   - 未知参数退出码 2。
   输出格式沿用现有探针：每行 `PASS\t<名字>\t…`，末尾 `total=N pass=N fail=0|…`。
6. `CMakeLists.txt` 补两个 target 与两处 `install(TARGETS ...)`。
7. `VERSION` 第三位 +1（开工时 `cat VERSION` 现读）。

## 不许

- 不改 `src/core/`、`src/fcitx5/`、`data/`、`assets/`、既有探针；不调排序权重、不加网络。
- 不许自己解析 `weights.tsv` / `undo.tsv` / `ngram.tsv`；判「条数、抑制」只走 `GlobalLearner` 的列表接口。
- 不许写盘：健康检查必须全靠 `std::filesystem::status` / `access()`，不许「写个临时文件试试可写」。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`、`~/.local/share/huixin/`。
- 不新增仓库外一次性脚本；所有数字来自 `./build/*-probe` 与本工具自身的真实输出。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 不提交、不推送、不开 PR；改完保持工作区有改动即可。

## 交付物

- `tools/doctor.cpp`、`tools/doctor_probe.cpp`、`CMakeLists.txt` 的两个 target 与 install、`VERSION`。
- `docs/verification/b125.md`，必须有 `## 3. 原始输出`：
  - `./build/huixin-doctor-probe` 全量输出；
  - `./build/huixin-doctor`（默认根）与 `--dir <夹具>`、`--tsv` 各一份；
  - 空夹具与坏行夹具两份；
  - `sha256sum` 夹具目录清单跑前跑后各一份；
  - `huixin-learn-probe`、`huixin-session-probe --cases tests/session/cases.tsv`、`huixin-config-probe` 的尾行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 最后一行、`./scripts/check-deb.sh` 末行。
- `## 4. 结论` 逐条核对验收点；`## 5. 遗留` 写清没覆盖到的部分（例如 fcitx5 配置键解析、插件是否加载）。

## 预算

最多 30 轮，构建最多 5 次。**第 3 次 Bash 之前先写出 `docs/verification/b125.md` 骨架**，
**第 8 次 Bash 之前必须已经落地 `tools/doctor.cpp`**。交付自检只认 `docs/verification/` 本轮有改动：文档缺失整轮判废。
