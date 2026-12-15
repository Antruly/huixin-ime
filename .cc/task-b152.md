# 任务：huixin-import 加 --data-dir（task-b152，Closes #827）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-replay`（b147）、`huixin-probe`（b148）、`huixin-settings learn`（b149）、`huixin-dict`（b151）都已支持
`--data-dir <目录>`，冻结数据根不用再借 `XDG_DATA_HOME`。`huixin-import` 还只认 `--to <root>`，
口径分叉。本单只动 `tools/import.cpp`，加同义开关，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 02f851d`（`VERSION=0.3.39`）上复现。

- `tools/import.cpp:26-61` `main()`：`argv[1..]` 循环里认 `--from` / `--from=` / `--to` / `--to=` / `--replace` /
  `--help|-h`，其余报 `未知参数: <arg>` + `printUsage()` 退 2；`--to` 用 `value()` 取下一个 argv，
  缺值打 `printUsage()` 退 2（`:44-48`）。
- `tools/import.cpp:14-18` `Options{from, to, replace}`；`printUsage()` 在 `:20-22`，
  文案为 `用法: huixin-import --from <dir> [--to <root>] [--replace]`。
- `tools/import.cpp:66-72`：`to` 为空先取 `huixin::importer::defaultDataHome()`（`tools/import_core.cpp:67-75`，
  `$XDG_DATA_HOME/huixin` 或缺省 `~/.local/share/huixin`），仍为空报 `找不到数据目录：给 --to` 退 2。
- `tools/import_core.cpp:179-186`：`runImport` 自己 `create_directories(options.to / "learning")`，
  目标根不必预先存在；所以 `--data-dir` 不做目录存在校验，语义与 `--to` 完全一致。
- `tools/import.cpp:1-5` 文件头注释列出 `--from` / `--to` / `--replace` 三项。
- 现状实测（会红）：`./build/huixin-import --from tests/import/tiny --data-dir build/b152-root`
  报 `未知参数: --data-dir`，`rc=2`。
- 无 `huixin-import` 专用 probe；验收走真实 CLI 输出 + `tests/import/tiny` 夹具，
  `./scripts/build.sh` 末尾 8 行照贴。

## 要做

1. `tools/import.cpp` 的 `main()` 参数解析循环里增加 `--data-dir` 与 `--data-dir=` 两种写法（任意位置可给）：
   - `--data-dir` 后没有值、或 `--data-dir=` 空串 → `printUsage()` + `return 2`（与 `--to` 缺值同口径）。
   - 取值存入 `options.to`（或等价字段），与 `--to` 完全同义；不要另做目录校验。
2. 优先级：`--to` > `--data-dir` > `defaultDataHome()`。两个开关同时给时以 `--to` 为准；
   都不给时行为与改前一致。文件头注释和 `printUsage()` 里补 `--data-dir <dir>`，写明与 `--to` 同义、`--to` 优先。
3. 只动 `tools/import.cpp` 与 `docs/verification/b152.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、`tools/import_core.*`、其它 `tools/*`。
- 不改 `runImport` 输出行格式、退出码语义与产物内容。
- 不为了测试写 `~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；夹具只落 `build/` 下，收尾可保留；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」，或只用 `build/` 相对路径）。

## 交付物

- `tools/import.cpp` 的改动。
- `docs/verification/b152.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前先把现二进制留一份（`cp build/huixin-import build/huixin-import-before`），贴一条改前会红的原始行
    （`--from tests/import/tiny --data-dir build/b152-root` 报 `未知参数`，`rc=2`）；
  - `tests/import/tiny` 夹具（确认其目录内容）下跑 `--from tests/import/tiny --data-dir build/b152-root`：
    贴命令、`rc=`、标准输出计数行，以及 `build/b152-root/learning/weights.tsv` 的内容（或行数 + `head`）；
  - 同一夹具再跑 `--data-dir=build/b152-root2`（等号写法）与缺省 `--to` 对照：产物 `cmp` 或逐行一致的结论；
  - `--to` 与 `--data-dir` 同时给时以 `--to` 为准：贴两条命令的落盘目录不同（`--to build/b152-to` 有产物，
    另一目录没有）；
  - 不给 `--data-dir` / `--to` 时与改前二进制对比：同一 `XDG_DATA_HOME=build/b152-xdg` 下输出与产物一致
    （贴 `cmp` 或 `sha256sum` 结论，时间戳列如不同请说明）；
  - 错误路径：`--from tests/import/tiny --data-dir`（缺值）、`--data-dir=`（空串）各自的 `rc=` 与报错行；
  - `./build/huixin-import --help` 里 `--data-dir` 那一行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb | tail -1`、
    `./scripts/check-deb.sh build/huixin-ime_*.deb | tail -1`（注意 build/ 可能有多个旧 deb，直接指定本轮产出的 deb）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 3 次。**第 3 次 Bash 之前先建 `docs/verification/b152.md` 骨架**（节标题 + 口径写满），
**第 8 轮之前必须改过 `tools/import.cpp`**。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
