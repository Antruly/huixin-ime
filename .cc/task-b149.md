# 任务：huixin-settings learn 子命令加 `--data-dir`，冻结数据根不用再借 `XDG_DATA_HOME`（task-b149，Closes #818）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

b147（PR #814，`65f2f89`）给 `huixin-replay`、b148（PR #817，`c0e4845`）给 `huixin-probe` 都加了 `--data-dir`，
冻结数据根不用再借 `XDG_DATA_HOME`。`huixin-settings learn …` 还没跟上：根写死在
`GlobalLearner::configFromEnv().dir`，复核 `learn list / stats / history / explain / drop / undo / doctor`
只能靠环境变量改根。本单只动 `tools/settings.cpp`，加同名开关，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main c0e4845`（`VERSION=0.3.39`）上复现。

- `tools/settings.cpp:1353-1363`：
  ```cpp
  int runLearn(int argc, char **argv) {
      if (argc < 3) { usage(std::cerr); return kExitUsage; }
      const std::string command = argv[2];
      const std::string root = huixin::GlobalLearner::configFromEnv().dir;
      if (root.empty()) { std::cerr << "找不到用户数据目录\n"; return kExitFail; }
  ```
  此后每个子命令都直接用这个 `root`（如 `:1290` `learnStats(root, …)`、`config.dir = root` 多处），
  改这一处即可覆盖全部 learn 子命令。
- `src/core/global_learner.cpp:143-148`：`configFromEnv()` 里 `config.dir = platform::dataDir();`，
  `LearnConfig::dir` 在 `src/core/global_learner.h:23-26`，权重落在 `<dir>/learning/weights.tsv`
  （`global_learner.cpp:155`）。
- 退出码 `tools/settings.cpp:39-42`：`kExitOk=0`、`kExitFail=1`、`kExitUsage=2`、`kExitNotFound=4`。
- `usage()` 在 `:2848`，learn 行从 `:2860` 起；help 末尾 `:2886` 有「学习数据根认 XDG_DATA_HOME 或
  ~/.local/share，再拼 huixin」。
- `selftest()` 在 `:1684`；现状 `./build/huixin-settings --selftest | tail -1` 是 `total=45 pass=45 fail=0`。
- 现状实测（会红）：`./build/huixin-settings learn stats --data-dir build/b149-red` → 打 `用法: huixin-settings <命令>`
  退 `rc=2`；同一根只能 `XDG_DATA_HOME=build/b149-red ./build/huixin-settings learn stats` 读到。
- 夹具行格式（`learning/weights.tsv`，制表符分隔，9 列）：
  `zg\t这个\t0.9000\t3\t3\t2026-12-07T21:06:42\t2026-12-07T21:06:42\tselect\t0`
  → `learn stats` 打 `entries=1 max=2000 suppress=0 bad=0`、`patterns=1`；`learn list --limit 3` 打
  `zg\t这个\t0.9000\t3\t3\tselect`、`source=main`、`total=1`。
- `learn stats` 的 `path=` 行是绝对路径（由传入的 root 拼出）。

## 要做

1. `tools/settings.cpp` 的 `runLearn()` 认 `--data-dir <目录>` 与 `--data-dir=<目录>`：
   在子命令分发之前把这些 token 从参数里摘掉（`argc`/`argv` 副本或 `std::vector<std::string>`，保留
   `argv[0]`/`argv[1]` 语义），子命令前或后都能给（`learn --data-dir <根> list --limit 3` 与
   `learn stats --data-dir <根>` 都生效）。原有子命令的 `argc` 精确计数不变。
2. 取到 `--data-dir` 的值就用它当 `root`，不再调 `configFromEnv().dir`；不给时保持现状。
3. 错误路径：`--data-dir` 后没有值、`--data-dir=` 空串 → `usage(std::cerr)` + `return kExitUsage`（2）；
   目录不存在或不是目录（`std::filesystem` 的 `exists` + `is_directory`，与 `tools/replay.cpp` 的
   `--data-dir` 校验同口径）→ `std::cerr << "数据目录不存在: " << dir << '\n'` + `return kExitFail`（1）。
   目录存在即可，不要求里面有 `learning/`。
4. `usage()` 补一行 `--data-dir` 说明（写在 learn 那段附近，注明「缺省用运行时的数据目录」）。
5. `selftest()` 加断言：带 `--data-dir <夹具根>` 与 `XDG_DATA_HOME=<父>` 两种口径 `learn stats` /
   `learn list` 输出一致；`--data-dir=` 空串 / 不存在目录两条错误路径的退出码；不给开关时行为不变。
   计数只增不减，必须全过。
6. 只动 `tools/settings.cpp` 与 `docs/verification/b149.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*` 文件；不动 `phrase` / `migrate` /
  `list` / `get` / `set` / `reload` 这些非 learn 子命令。
- 不改任何子命令的输出格式、排序与既有退出码语义（`learn drop` 找不到仍是 4，栈空 undo 仍是 4）。
- 不为了测试写 `~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置（只读默认根可以）；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （`learn stats` 的 `path=` 行照抄时把家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」）。

## 交付物

- `tools/settings.cpp` 的改动。
- `docs/verification/b149.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前先 `cp build/huixin-settings build/huixin-settings-before` 留基线，贴一条会红的原始行
    （改前 `learn stats --data-dir build/b149-root/huixin` 打用法、`rc=2`）；
  - 冻结夹具根 `build/b149-root/huixin/learning/weights.tsv` 的构造（2–3 行，列格式照上）与两组
    `sha256sum`：`XDG_DATA_HOME=build/b149-root ./build/huixin-settings learn stats` 对照
    `./build/huixin-settings learn stats --data-dir build/b149-root/huixin`：两组输出**去掉/脱敏 `path=` 行后**
    或整段比较（若整段比则 `path=` 一致才算数；不一致就贴出差异并说明），再各贴一份原始输出；
    `--data-dir=<根>` 形式同样贴一组；另对 `learn list --limit 3`、`learn explain zg`、`learn history`
    各贴一组带 `--data-dir` 的原始输出；
  - 写侧隔离：把夹具根拷一份，`learn drop zg 这个`（或 `learn undo`）在拷贝上跑，贴 `rc=` 与两处
    `sha256sum`（拷贝变了、默认根 `~/.local/share/huixin/learning/weights.tsv` 前后一致；
    默认根不存在就写「不存在」）；
  - 不给 `--data-dir` 时与改前二进制 `cmp`：同一个 `XDG_DATA_HOME=build/b149-root` 下两条命令输出一致；
  - 错误路径：`learn stats --data-dir`（缺值）、`learn stats --data-dir=`（空串）、
    `learn stats --data-dir build/b149-不存在` 各自的 `rc=` 与报错行；
  - 子命令前的写法：`learn --data-dir build/b149-root/huixin list --limit 3` 的原始输出；
  - `./build/huixin-settings --selftest | tail -1`；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb | tail -1`、`./scripts/check-deb.sh build/huixin-ime_*.deb | tail -1`。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 3 次。**第 3 次 Bash 之前先建 `docs/verification/b149.md` 骨架**（节标题 + 口径写满），
**第 8 轮之前必须改过 `tools/settings.cpp`**。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
