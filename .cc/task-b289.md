# 任务：b289——huixin-typos 增加 --path <文件>（task-b289，Closes #1259）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-typos` 只有 `--data-dir <目录>`，表路径固定拼成 `<目录>/learning/typos.tsv`。同族的 `huixin-dict` 有 `--path <文件>` 覆盖默认位置（`--path` 优先于 `--data-dir`）；要把一份放在任意位置的 `typos.tsv`（备份、夹具、迁移前核对）交给 `huixin-typos`，现在会被当未知参数退 2。本单把 `--path` 补上，口径与 `huixin-dict` 对齐。

## 已核实事实

- `origin/main` = `b8006a8`，`cat VERSION` = `0.4.16`；开工现读，第三位 +1（`0.4.16` → `0.4.17`）。
- 本机实测（`./scripts/build.sh` 产物）：
  - `./build/huixin-typos list --path <tmp>/t.tsv` → 打用法到 stderr，`rc=2`；
  - `./build/huixin-typos --help | grep -- --path` → 无输出（帮助里只有 `--data-dir`）；
  - `./build/huixin-dict list --path <tmp>/d.txt` → `total=0 bad=0`，`rc=0`；
  - `./build/huixin-typos --selftest` → 末行 `total=18 pass=18 fail=0`，`rc=0`；
  - `./build/huixin-typos --version` → `huixin-typos 0.4.16`。
- `tools/typos.cpp`：
  - 第 33-44 行 `usage()`：列出 `--version`、`--selftest`、`list/add/remove/prune`、`--data-dir <目录>`、`--json`，**没有 `--path`**；
  - 第 439-452 行 `resolvePath(path, dataDir, err)`：只从 `dataDir` 或 `huixin::platform::dataDir()` 拼 `<root>/learning/typos.tsv`；
  - 第 926-947 行 `main()`：`argv[1]` 取子命令后，从 `argv[2]` 起摘 `--json`、`--data-dir`（含 `=` 写法），其余进 `args`；`--path` 落进 `args` 后被子命令参数个数检查打回用法错误（`rc=2`）；
  - `selftest()` 第 12 条（第 756-772 行）是 `resolvePath` 的 `--data-dir 优先且默认走临时目录`，目前共 18 条断言。
- 只读口径：`list` / `remove` 未命中 / `prune` 无改动时缺文件不建目录（selftest 第 1、2、14 条已锁），加 `--path` 后必须保持。

## 要做

1. `tools/typos.cpp`：
   - `usage()` 补一行 `--path <文件>`：说明覆盖默认位置 `<数据根>/learning/typos.tsv`、`--path` 优先于 `--data-dir`。
   - `main()` 参数摘取补 `--path <文件>` 与 `--path=<文件>`：空值或缺少值一律打用法到 stderr、退 2；与 `--data-dir` 同给时 `--path` 胜出。
   - 路径判定：给了 `--path` 就直接用该文件路径（不拼 `learning/`、不要求所在目录存在，读缺文件仍按各子命令原有口径处理）；只给 `--data-dir` 时行为不变（`<目录>/learning/typos.tsv`）；两者都没给时仍走 `huixin::platform::dataDir()`。
   - 不改四个子命令的文本/JSON 输出格式、退出码与「只读不建目录」行为。
2. `selftest()` 补断言（原 18 条，至少补 2 条，`total` ≥ 20）：
   - 至少一条证明 `--path` 优先于 `--data-dir`（两者同时给出时落点是 `--path` 指定的文件）；
   - 至少一条证明 `--path` 空值或缺少值退 2（可用子进程重入或抽出参数解析函数直接调，方式自选，但不能只测 `resolvePath` 一个纯函数就交差）。
   - 原第 12 条 `--data-dir 优先且默认走临时目录` 保持通过。
3. `VERSION` 第三位 +1（现读后 +1，本轮预期 `0.4.16` → `0.4.17`）。
4. 建 `docs/verification/b289.md`，按交付物给原始输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只改 `tools/typos.cpp`、`VERSION`、`docs/verification/b289.md`；不改 `src/`、`tools/dict.cpp`、`scripts/`、`CMakeLists.txt`、其它工具。
- 不启动 `fcitx5`，不碰 `dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 不新增外部依赖；不改 `huixin-dict`；不给 `huixin-typos` 加 `export`/`import` 等本单没要求的子命令。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b289.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `huixin-typos` 支持 `--path <文件>` / `--path=<文件>`，优先级 `--path` > `--data-dir` > 默认；selftest 至少 20 条全过；`VERSION` 第三位 +1。
- `docs/verification/b289.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b289.md`、`tools/typos.cpp`）；
  - `cat VERSION`；
  - `./build/huixin-typos --help | grep -- --path` 的原始输出；
  - `./build/huixin-typos list --path <tmp>/t.tsv`（缺文件）的 `rc=` 与输出，及 `<tmp>` 下目录是否被创建；
  - 先 `add` 一条再 `list --path <tmp>/t.tsv` / `list --path <tmp>/t.tsv --json` 的原始输出；
  - `./build/huixin-typos list --path <tmp>/t.tsv --data-dir <tmp>/other`（`--path` 优先于 `--data-dir`，`<tmp>/other` 下不放表）的原始输出；
  - `./build/huixin-typos list --path= ; echo rc=$?` 与 `./build/huixin-typos list --path ; echo rc=$?` 的 stderr 与 `rc=2`；
  - `./build/huixin-typos list --data-dir <tmp>/root`（默认 `<root>/learning/typos.tsv` 未变）的原始输出；
  - `./build/huixin-typos --selftest` 末行 `total=<N> pass=<N> fail=0`（N ≥ 20）与新增断言行；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–3。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 10 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b289.md` 骨架**（节标题 + 口径写满），再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
