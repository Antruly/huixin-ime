# 任务：huixin-doctor 加 `--selftest`（task-b180，Closes #908）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-settings`、`huixin-theme`（b174）、`huixin-dict`（b176）、`huixin-import`（b177）与
`huixin-learn-report`（b178）都有 `--selftest`，`huixin-doctor` 还没有：
`./build/huixin-doctor --selftest` 落到未知选项分支，stderr 打
`huixin-doctor: 不认识的选项: --selftest` 加用法，stdout 空，退 2（issue #908）。
本单只补 `--selftest`，不改现有七节检查、建议与输出。只改 `tools/doctor.cpp`、`tools/doctor.h`、
`VERSION`，新建 `docs/verification/b180.md`。

## 已核实事实

以下均在 `origin/main c552e9e`（`VERSION=0.3.44`）的 worktree 跑 `./scripts/build.sh` 后实测。

- 现状：
  - `./build/huixin-doctor --selftest` → stdout 空，stderr 首行
    `huixin-doctor: 不认识的选项: --selftest` 接用法，`rc=2`。
  - `./build/huixin-doctor --version` → `huixin-doctor 0.3.44`，`rc=0`（参数任意位置都能命中）。
  - `./build/huixin-doctor --help` → 用法打到 stdout，`rc=0`，帮助里没有 `--selftest` 行。
  - `./build/huixin-doctor --json --tsv` → stderr `huixin-doctor: --json 与 --tsv 不能同时使用` 加用法，
     stdout 空，`rc=2`。
  - `./build/huixin-doctor --dir`（缺值）→ stderr `huixin-doctor: --dir 缺值` 加用法，`rc=2`。
  - `./build/huixin-doctor --dir /nonexistent-xyz` → 七节文本表，末行
    `warn  结论/总览   ok=10 warn=14 fail=0`，`rc=3`（该机实测；ok/warn 数字随宿主词典与配置而变，
    自检别把这些绝对值写死）。
  - `./build/huixin-doctor --dir /nonexistent-xyz --json` → 单行 JSON，字段
    `status` / `ok` / `warn` / `fail` / `rows`，`rows` 每项 `section/item/status/value`，`rc=3`。
  - `./build/huixin-doctor --dir /nonexistent-xyz --tsv` → 每行 3 列 `节/项\t状态\t值`，无表头，`rc=3`。
  - `./build/huixin-doctor-probe` → `total=107 pass=107 fail=0`。
- `tools/doctor.cpp`（23 行）：`main()` 先扫任意位置的 `--version` 打
  `huixin-doctor <HUIXIN_VERSION>` 退 0；再把参数收进 `args` 调
  `huixin::doctor::run(args, std::cout, std::cerr)`。目前没有 `--selftest` 分支，也没有 `runCli` 拆分。
- `tools/doctor.h`（752 行，头文件即实现，工具与探针共用）：
  - `:34-46` `Row`；`:49-57` `Options`（`dir` / `tsv` / `json`）。
  - `:65-76` `helpText()`：已有 `--version` 行，没有 `--selftest` 行。
  - `:79-149` `parseArgs()`：`-h/--help` → `Help`；`--dir`（含 `--dir=`）优先于 `--data-dir`（含 `=`）；
    `--tsv` / `--json` 互斥报 `--json 与 --tsv 不能同时使用`；未知 `-` 开头报 `不认识的选项: <arg>`；
    位置参数报 `多余的参数: <arg>`；缺值报 `--dir 缺值` / `--data-dir 缺值`。
  - `:688-752` `run(args, out, err)`：`Help` 打 `helpText()` 退 0；`Error` 打
    `huixin-doctor: <error>\n<helpText()>` 退 2；否则取 `options.dir.empty() ? platform::dataDir() : options.dir`，
    读不了会出 `warn`/`fail`；`checkRoot/checkLearning/checkDictionaries/checkEngine/checkConfig` →
    统计 ok/warn/fail（不计建议与结论行）→ `buildAdvice(rows, root)` 追加建议节 →
    追加 `结论/总览` 行 → `options.json ? writeJson : writeRows(rows, options.tsv, out)`；
    `fail>0` 退 4，`warn>0` 退 3，否则退 0。
  - 全程只读：不建目录、不写文件、不加锁（文件头注释）。
  - 配置项读 `~/.config/fcitx5/conf/huixin.conf`（走 `HOME`/`XDG_CONFIG_HOME`），自检必须把
    `HOME`、`XDG_DATA_HOME`、`XDG_CONFIG_HOME` 都指到 `mkdtemp` 临时目录，不读真实 HOME。
- 同口径参考：`tools/learn_report.cpp:28` `runCli`、`:213` `selftest()`、`:269` Harness
  （`PASS\t名字` / `FAIL\t名字`，末行 `total=<n> pass=<n> fail=<n>`，全过退 0、有失败退 1），
  临时目录用 `mkdtemp`，收尾 `std::filesystem::remove_all`；`tools/doctor_probe.cpp` 直接包含
  `doctor.h` 调 `detail::` 内部函数，改头文件时别破坏这些符号。

## 要做

1. `tools/doctor.h`：
   - `helpText()` 增一行 `  --selftest        在临时目录里跑内置自检`（与 b178 同一列宽）。
   - 头文件里加 `selftest()`（或实现在 `doctor.cpp`，但 `doctor.h` 里要有声明/可调用的入口，
     并保持 `doctor_probe` 照旧编译通过）：在 `mkdtemp` 临时目录里跑自检，
     `HOME`、`XDG_DATA_HOME`、`XDG_CONFIG_HOME` 都指向临时目录内，结束时 `remove_all` 清理。
   - 逐项输出 `PASS\t名字` / `FAIL\t名字`，末行 `total=<n> pass=<n> fail=<n>`；全过退 0，有失败退 1。
2. `tools/doctor.cpp`：`main()` 在 `--version` 扫描之后、`run(...)` 之前加
   `argc >= 2 && std::string(argv[1]) == "--selftest"` 调 `selftest()`。
   如自检需要测退出码/输出，把 `run` 调用的参数列与输出流保持原样即可（`run()` 已接受 `ostream`）。
3. 自检至少覆盖以下具名用例（不依赖宿主装了哪些词典/模型/配置的具体数值）：
   - `帮助含 --selftest`：`--help` 退 0，stdout 含 `--selftest` 行，stderr 空；
   - `未知选项退 2`：`--bogus` 退 2，stdout 空，stderr 含 `不认识的选项: --bogus` 与 `用法:`；
   - `缺值退 2`：`--dir` 无参数退 2，stderr 含 `--dir 缺值`；
   - `--json --tsv 互斥退 2`：stderr 含 `--json 与 --tsv 不能同时使用`，stdout 空；
   - `--dir 不存在退 3`：`--dir <临时不存在的路径>` 退 3，stdout 含 `结论` 与 `总览`，stderr 空；
   - `--json 单行自洽`：同一存在但空的临时根上 `--json` 输出恰一行且可解析，字段
     `status`/`ok`/`warn`/`fail`/`rows` 齐全；`ok+warn+fail` 等于 `rows` 里事实行（不含 `建议` 与
     `结论` 节）的条数；`status` 与计数一致（fail>0→`fail`，warn>0→`warn`，否则 `ok`）；
   - `--tsv 三列`：每行按 `\t` 切正好 3 列，无表头，`rc=3`；
   - `建议行数等于 warn+fail 事实行数`：每条建议的 `item` 是 `节/项` 且对应一条非 ok 的事实行；
     若全 ok（宿主恰好都 ok），至少有 `建议/无` 一行；
   - `--dir 优先于 --data-dir`：两个参数给不同夹具根，两种顺序都读到 `--dir` 那根
     （输出里的数据根是 `--dir` 的值）；
   - `默认数据根未建目录`：跑完所有用例后 `$XDG_DATA_HOME/huixin` 与 `$HOME/.local/share/huixin` 都不存在；
   - `临时根已清理`：`remove_all` 后 `mkdtemp` 临时根不存在。
   自检必须恢复/隔离环境变量：用临时目录跑，不要读真实 `~/.local/share/huixin` 与
   `~/.config/fcitx5/conf/huixin.conf`，也不要往那儿写任何东西。
4. 不带 `--selftest` 时，`--help`、`--version`、文本表、`--tsv`、`--json` 的输出与退出码
   与改前逐字节一致（帮助只多 `--selftest` 一行），`huixin-doctor-probe` 仍为 107/107。
5. 只改 `tools/doctor.cpp`、`tools/doctor.h`、`VERSION`（开工时 `cat VERSION` 现读，第三位 +1），
   新建 `docs/verification/b180.md`。不动 `tools/doctor_probe.cpp`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、其它 `tools/` 文件、`CMakeLists.txt`、`scripts/`、`.github/`、其它 `docs/`。
- 不改七节检查内容、建议文案、JSON 字段、TSV 列数、退出码语义；`--selftest` 不得写默认数据根或真实 HOME。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：夹具放 `mktemp -d`，贴输出时把 `$HOME`/`$XDG_DATA_HOME`
  开头的路径改写成 `~` 或 `<临时目录>` 并注明已脱敏。

## 交付物

- `tools/doctor.cpp`、`tools/doctor.h` 改动、`VERSION` 第三位 +1。
- `docs/verification/b180.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-doctor --selftest` 全文（含末行 `total=<n> pass=<n> fail=0`）与 `rc=`；
  - 不碰真实数据证明：
    `tmp=$(mktemp -d); XDG_DATA_HOME=$tmp/data HOME=$tmp/home XDG_CONFIG_HOME=$tmp/cfg ./build/huixin-doctor --selftest >/dev/null; echo rc=$?; echo "residual=[$(ls -A "$tmp")]"` 无残留；
  - 回归：不带 `--selftest` 的 `--help` / `--version` / 文本表 / `--tsv` / `--json` /
    未知选项 / `--json --tsv` 各一条原始输出与退出码，并贴 `./build/huixin-doctor-probe` 末行
    证明 `total=107 pass=107 fail=0`；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_<VERSION>_amd64.deb`
    末尾汇总行（36/36）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b180.md` 骨架，
第 10 次之前改过 `tools/doctor.cpp`、`tools/doctor.h` 与 `VERSION`。
禁止仓库外一次性脚本（夹具用 `mkdtemp` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b180.md` 骨架**（节标题 + 口径写满），再动代码。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
