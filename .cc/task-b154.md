# 任务：huixin-doctor 加 --data-dir（task-b154，Closes #833）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-replay`（b147）、`huixin-probe`（b148）、`huixin-settings learn`（b149）、`huixin-dict`（b151）、
`huixin-import`（b152）、`huixin-learn-report`（b153）都已支持 `--data-dir <目录>`，冻结数据根不用再借
`XDG_DATA_HOME`。`huixin-doctor` 仍只认 `--dir <路径>`，口径差最后这一处。本单只动 `tools/doctor.h` 与
`tools/doctor_probe.cpp`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main ceddda2`（`VERSION=0.3.39`）上复现。

- `tools/doctor.h:65-74` `helpText()`：`用法: huixin-doctor [选项]`，`:69` 是
  `--dir <路径>      数据根；缺省用运行时的数据目录`。
- `tools/doctor.h:78-124` `parseArgs(args, options, error)`：`:85` `if (arg == "--dir")` 取 `args[++i]`，
  缺值报 `--dir 缺值`、空串报 `--dir 不能为空`；`:95` `else if (arg.rfind("--dir=", 0) == 0)` 取
  `arg.substr(6)`，空串同报错。未知选项落到 `error = "不认识的选项: " + arg`。
- `tools/doctor.h:54-62` `Options` 只有 `std::string dir`（`:57`）、`bool tsv`（`:59`）、`bool json`（`:61`）。
- `tools/doctor_probe.cpp` 现有断言总数 `total=100 pass=100 fail=0`；`:254` `runDoctor()` 起子进程，
  `:1240-1270` 已有 `parseArgs` 断言块（可仿照 `--json` 那段的 `parse` lambda）。
- 现状实测（会红）：`./build/huixin-doctor --data-dir build --tsv` 打印
  `huixin-doctor: 不认识的选项: --data-dir` + 完整 help，`rc=2`；`./build/huixin-doctor --dir build --tsv` 退出码 3（有 warn）。

## 要做

1. `tools/doctor.h` 的 `parseArgs()` 增加 `--data-dir` 与 `--data-dir=` 两种写法（任意位置可给）：
   - 取值写入 `options.dir`（与 `--dir` 同一个字段）；`--dir` 与 `--data-dir` 同时给时以 `--dir` 为准，
     不论先后顺序（`--data-dir B --dir A` 与 `--dir A --data-dir B` 都取 A）。
   - 缺值或空串 → `ParseStatus::Error`，`error` 非空（与 `--dir` 缺值同口径）。
2. `helpText()` 在 `--dir` 行下补一行 `--data-dir <路径>  与 --dir 同义，--dir 优先`。
3. `tools/doctor_probe.cpp` 增加断言（计数只增不减，基线 `total=100`）：
   - `--data-dir /tmp/a` 与 `--data-dir=/tmp/a` 都解析成功且 `dir == "/tmp/a"`；
   - `--data-dir` 缺值与 `--data-dir=` 空串各自 `ParseStatus::Error` 且 `error` 非空；
   - `--dir A --data-dir B` 与 `--data-dir B --dir A` 都得到 `dir == A`；
   - 新增后 `./build/huixin-doctor-probe` 全过，把新的 `total=` 写进文档。
4. 只改 `tools/doctor.h`、`tools/doctor_probe.cpp` 与 `docs/verification/b154.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `--dir`、`--tsv`、`--json`、`-h/--help` 既有语义、退出码与输出格式。
- 不为了测试写 `~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；夹具只落 `build/` 下；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」，或只用 `build/` 相对路径）。

## 交付物

- `tools/doctor.h` 与 `tools/doctor_probe.cpp` 的改动。
- `docs/verification/b154.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留一份旧二进制（`cp build/huixin-doctor build/huixin-doctor-before`），
    贴改前会红的原始行（`--data-dir build --tsv` 报 `不认识的选项: --data-dir`，`rc=2`）与 `--dir build --tsv` 的 `rc=3` 行；
  - 造两个夹具根：`build/b154-empty`（空目录）与 `build/b154-root`（有 `learning/weights.tsv` 的根，
    可手写几行合法行或从 `tests/` 现成夹具复制，贴出文件内容与行数）；
  - 同一夹具根上跑 `--dir build/b154-root --tsv`、`--data-dir build/b154-root --tsv`、
    `--data-dir=build/b154-root --tsv`，贴三条原始输出并给 `cmp`/逐字节一致的结论
    （两侧退出码会因 warn 为 3，属正常，写清 `rc=`）；
  - `--dir` 与 `--data-dir` 同时给：`--dir build/b154-root --data-dir build/b154-empty --tsv` 与反过来
    两条命令的原始输出，证明以 `--dir` 为准（一个指向有数据根、一个指向空根，输出不同即证）；
  - 错误路径：`--data-dir`（缺值）、`--data-dir=`（空串）各自的 `rc=` 与报错行；
  - `./build/huixin-doctor --help` 里 `--data-dir` 那一行；
  - `./build/huixin-doctor-probe | tail -3` 的 `total=` 行（全过）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb | tail -1`、
    `./scripts/check-deb.sh build/huixin-ime_<本轮版本>_amd64.deb | tail -1`（build/ 可能有多个旧 deb，直接指定本轮产出的 deb）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 3 次。**第 3 次 Bash 之前先建 `docs/verification/b154.md` 骨架**（节标题 + 口径写满），
**第 8 轮之前必须改过 `tools/doctor.h`**。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
