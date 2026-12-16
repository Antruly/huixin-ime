# 任务：huixin-learn-report 加 `--selftest`（task-b178，Closes #904）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-settings`、`huixin-theme`（b174）、`huixin-dict`（b176）与 `huixin-import`（b177）都有
`--selftest`，`huixin-learn-report` 还没有：`./build/huixin-learn-report --selftest` 落到未知选项
分支，打 `huixin-learn-report: 不认识的选项: --selftest` 加用法到 stderr，退 2（issue #904）。
本单只补 `--selftest`，不改现有报告输出。只改 `tools/learn_report.cpp`、`VERSION`，新建
`docs/verification/b178.md`。

## 已核实事实

以下均在 `origin/main c8fe775`（`VERSION=0.3.43`）上核对。

- 现状实测（worktree 跑 `./scripts/build.sh` 后）：
  - `./build/huixin-learn-report --selftest` → stderr `huixin-learn-report: 不认识的选项: --selftest`
    加用法，stdout 空，`rc=2`。
  - `./build/huixin-learn-report --version` → `huixin-learn-report 0.3.43`，`rc=0`。
  - `./build/huixin-learn-report --help` → 用法打到 stdout，`rc=0`，帮助里没有 `--selftest` 行。
  - `./build/huixin-learn-report --dir /nonexistent-xyz` → stdout `没有学习数据：/nonexistent-xyz/learning/weights.tsv`，`rc=0`；
    带 `--json` → `{"entries":[],"suppressed":[]}`，`rc=0`。
  - `./build/huixin-learn-report-probe` → `total=97 pass=97 fail=0`。
- `tools/learn_report.cpp`（110 行）结构：
  - `:11-17` 退出码常量：`kExitOk=0` / `kExitUsage=2` / `kExitUnreadable=3`。
  - `:20-30` `main()` 先扫 `argv` 任意位置的 `--version`，再把参数收进 `args`。
  - `:34-43` `parseArgs` 分发：`Help` → `helpText()` 打 stdout 退 0；`Error` → stderr 打
    `huixin-learn-report: <error>` 加 `helpText()` 退 2。
  - `:46-50` `resolveDataRoot(options)` + `inspect(root)`；`Unreadable` → stderr 打原因退 3。
  - `:51-70` `Missing`：`--json` 打空两表退 0；`--html` 写空报告文件（失败退 3）；否则打
    `没有学习数据：<weights 路径>` 退 0。
  - `:72-80` `LearnConfig`（`enabled=true`、`dir=root`）构造 `GlobalLearner`；读不了 stderr 打
    `huixin-learn-report: 读不了学习数据：<path>` 退 3。
  - `:81-109` `--json` → `writeJson`；`--html` → `writeHtmlFile`（两节都不受 `--suppressed` 影响）；
    `--tsv` → `writeTsv`；否则 `writeTable`。
- `tools/learn_report.h`（头文件即实现，共 ~740 行）：
  - `:24-52` `Options`（`dir` / `limit=20` / `pattern` / `source` / `since` / `suppressed` / `tsv` /
    `html` / `json`）。
  - `:240-260` `helpText()`，已有 `--version` 行，没有 `--selftest` 行。
  - `:262-420` `parseArgs()`：`--dir` 优先于 `--data-dir`；`--pattern` 与位置参数同义（第二个位置参数
    → `多余的参数`）；`--limit` 非负整数；`--since` 要合法 `YYYY-MM-DD`；`--suppressed` / `--tsv` /
    `--json` / `--html`；未知 `-` 开头 → `不认识的选项: <arg>`；
    互斥：`--tsv`+`--html`、`--json`+`--tsv`、`--json`+`--html` 都报错退 2。
  - `:422-428` `resolveDataRoot()`；`:430-490` `inspect()`（`Ready` / `Missing` / `Unreadable`）；
    `:492-517` `select()`（pattern 去撇号归一、source、since 按 `last` 前 10 位比、limit 截断，保持
    入参顺序）；`:519-551` `writeTable()`（首行 `学习数据: <root> 表=entries|suppressed 总数=<n>`，
    表头 `pattern target w nEff sessions source first last`，末行 `total=<n>`，空时 `无条目`）；
    `:553-563` `writeTsv()`（8 列，`w` 取 4 位）；`:565-599` `writeJson()`
    （`{"entries":[...],"suppressed":[...]}`）；`:601-663` `writeHtml()`；
    `:665-...` `writeHtmlFile()`（同目录临时文件再 rename，失败清临时文件）。
- 权重文件格式（`src/core/global_learner.cpp:493-495`、`kSuppressSource` 在 `global_learner.h:245`）：
  9 列 `pattern<TAB>target<TAB>w<TAB>nEff<TAB>sessions<TAB>first<TAB>last<TAB>source<TAB>picks`；
  `source == suppress` 的行进抑制表，且 `w < kSuppressFloor(0.01)` 直接丢弃不当坏行。
  `listEntries()` / `listSuppressions()` 按 `w` 降序。
- 夹具实测（临时根 `root/learning/weights.tsv` 写 2 正向 + 1 抑制）：
  - 表格首行 `学习数据: <root> 表=entries 总数=2`，末行 `total=2`；
  - `--tsv` 每行 8 列、权重 `0.9000` / `0.6000`；
  - `--json` 一行 `{"entries":[{"pattern":"nihao",...},...],"suppressed":[{"pattern":"zg",...}]}`；
  - `--suppressed` 只列抑制表 `total=1`；
  - `--html <文件>` 写出 `<!DOCTYPE html>`，含 `<title>会心输入法学习报告</title>` 与
    `正向权重` / `抑制权重` 两节。
- 数据根：`platform::dataDir()` 取 `$XDG_DATA_HOME/huixin`，缺省 `~/.local/share/huixin`
  （`src/core/platform.h`）。自检必须自己把 `HOME`、`XDG_DATA_HOME`、`XDG_CONFIG_HOME` 指到
  `mkdtemp` 临时目录，不碰真实学习数据与真实 HOME。
- 同口径参考：`tools/settings.cpp:2101-2120` `Harness`（`PASS\t名字` / `FAIL\t名字`，
  末行 `total=<n> pass=<n> fail=<n>`）、`tools/settings.cpp:2215-2245` `mkdtemp` 临时 HOME +
  `setenv`、`tools/settings.cpp:4464-4470` `remove_all` 清理、`tools/import.cpp`（b177）的
  `runCli(argc, argv, out, err)` 与 `selftest()` 分派写法。

## 要做

1. `tools/learn_report.h` 的 `helpText()` 增一行
   `  --selftest        在临时目录里跑内置自检`。
2. `tools/learn_report.cpp` 的 `main()` 里，在 `--version` 扫描之后、`parseArgs` 之前，加
   `argc >= 2 && std::string(argv[1]) == "--selftest"` 的分支调用 `selftest()`。
   自检在 `mkdtemp` 临时目录里跑：`HOME`、`XDG_DATA_HOME`、`XDG_CONFIG_HOME` 都指到临时目录内，
   结束时 `remove_all` 清理；逐项 `PASS\t名字` / `FAIL\t名字`，末行
   `total=<n> pass=<n> fail=<n>`，全过退 0，有失败退 1。
   需要测 CLI 退出码/输出时，沿用 b177 的 `runCli(argc, argv, out, err)` 拆分（`main()` 调它），
   使 `--selftest` 不必起子进程。
3. 自检至少覆盖以下各项（每项一个具名用例）：
   - 未知选项 `--bogus` 退 2，stderr 含 `不认识的选项` 与用法；缺值（如 `--dir` 无参数）退 2；
   - 数据根不存在：文本 `没有学习数据：<路径>/learning/weights.tsv`、`rc=0`；`--json` 给
     `{"entries":[],"suppressed":[]}`、`rc=0`；
   - 夹具 5 条正向 + 1 条抑制（9 列，`suppress` 来源）：表格首行 `总数=5`、末行 `total=`，按 `w` 降序；
     `--tsv` 8 列且 `w` 4 位小数与盘上一致；`--json` 两节各自过滤；
   - `--suppressed` 只列抑制表；`--pattern`（含撇号写法，如 `z'g`）与位置参数等价；
     `--source` / `--since` 过滤；`--limit 1` 只留一条；`--limit 0` 不限；
   - 互斥三组：`--tsv --html`、`--json --tsv`、`--json --html` 都退 2；
   - `--html <临时文件>` 写出含标题与 `正向权重` / `抑制权重` 两节、`total=`/条目数与夹具一致；
     `--html <不存在目录>/x.html` 退 3 且 stderr 含 `写不了报告`；
   - `--dir` 优先于 `--data-dir`（两个都指不同夹具根时读 `--dir` 那个）；
   - 自检结束临时根被清掉（或由 `remove_all` 删除），并且没有在默认数据根（`$XDG_DATA_HOME/huixin`
     或 `$HOME/.local/share/huixin`）建目录/写文件。
4. 不带 `--selftest` 时所有选项、文本/TSV/JSON/HTML 输出与退出码逐字节不变（帮助只多 `--selftest` 一行）。
5. 只改 `tools/learn_report.cpp`、`tools/learn_report.h`、`VERSION`（开工时 `cat VERSION` 现读，
   第三位 +1），新建 `docs/verification/b178.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、其它 `tools/` 文件、`CMakeLists.txt`、`scripts/`、`.github/`、
  其它 `docs/`。
- 不改现有报告格式、筛选口径、JSON 字段与退出码；`--selftest` 不得写默认数据根或真实 HOME。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：夹具放 `mktemp -d`，贴输出时把 `$HOME`/`$XDG_DATA_HOME`
  开头的路径改写成 `~` 或 `<临时目录>` 并注明已脱敏。

## 交付物

- `tools/learn_report.cpp`、`tools/learn_report.h` 改动、`VERSION` 第三位 +1。
- `docs/verification/b178.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-learn-report --selftest` 全文（含末行 `total=<n> pass=<n> fail=0`）与 `rc=`；
  - 不碰真实数据证明：
    `tmp=$(mktemp -d); XDG_DATA_HOME=$tmp/data HOME=$tmp/home ./build/huixin-learn-report --selftest >/dev/null; ls -A "$tmp"` 无残留；
  - 回归：不带 `--selftest` 的文本表 / `--tsv` / `--json` / `--suppressed` / `--html` /
    数据根不存在 / 未知选项 各一条原始输出与退出码，证明与改前一致；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_<VERSION>_amd64.deb`
    末尾汇总行（36/36）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b178.md` 骨架，
第 10 次之前改过 `tools/learn_report.cpp` 与 `VERSION`。
禁止仓库外一次性脚本（夹具用 `mktemp -d` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b178.md` 骨架**（节标题 + 口径写满），再动代码。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
