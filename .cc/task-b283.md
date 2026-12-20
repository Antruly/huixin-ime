# 任务：b283——huixin-learn-report 增加 --typos 列出用户敲错表（task-b283，Closes #1241）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-learn-report` 只列权重表（`learning/weights.tsv` / `app-weights.tsv`），看不到用户敲错表 `learning/typos.tsv`；`huixin-typos list` 虽能列，但它是管理工具，学习报告没有敲错表这块视图。本单给 `huixin-learn-report` 加只读的 `--typos` 视图。

## 已核实事实

- `origin/main` = `8868aeb`（b282-r2 已合），该 commit 的 `VERSION` 现读为 `0.4.11`（`git show origin/main:VERSION`）。开工先把 `VERSION` 第三位 +1（`0.4.11` → `0.4.12`）。
- 当前行为（`origin/main` 构建产物）：
  - `./build/huixin-learn-report --typos` → stderr 首行 `huixin-learn-report: 不认识的选项: --typos` + 用法，退 2。
  - 数据根只有 `learning/typos.tsv`、没有 `weights.tsv` 时：`--json` 输出 `{"entries":[],"suppressed":[]}`；`--quiet` 输出 `没有学习数据：<root>/learning/weights.tsv`，退 0。
  - `./build/huixin-learn-report --selftest` 末行 `total=21 pass=21 fail=0`。
- `huixin-typos list --data-dir <root>` 在夹具（`# c`、空行、`abc\tdef`、`badline`、`xyz\tuvw`、`abc\tghi`）上输出三条（保留顺序与重复 `from`）与末行 `total=3 bad=1`；`--json` 为 `{"path":"<root>/learning/typos.tsv","entries":[{"from":"abc","to":"def"},{"from":"xyz","to":"uvw"},{"from":"abc","to":"ghi"}],"total":3,"bad":1}`。
- `tools/learn_report.h`（本次唯一改动头文件）：
  - `Options` 在 `:24-49`（`dir/limit/pattern/source/since/suppressed/scope/app/quiet/tsv/html/json`，没有 `typos`）。
  - `helpText()` 在 `:246-267`；第 1 条 selftest 断言匹配子串 `  --selftest        在临时目录里跑内置自检`，这行别改每个空格的宽度。
  - `parseArgs()` 在 `:270`，选项互斥检查集中在 `:447-458`；位置参数（`pattern`）在 `:434-445` 收集。
  - `resolveDataRoot()` 在 `:463`；`inspect()` 在 `:487`（只认 `weights.tsv` / `app-weights.tsv`）；`writeTable()` 在 `:578`；`writeTsv()` 在 `:626`；`writeJson()` 在 `:645`；`writeHtml()` 在 `:689`。
- `tools/learn_report.cpp`：`runCli()` 在 `:51` 调 `inspect()`，`:56-74` 是 Missing 分支，`:76-85` 才建 `GlobalLearner`，`:141-146` 按 `tsv/quiet/table` 分派；`selftest()` 在 `:252`。
- 行解析口径以 `tools/typos.cpp` 的 `isLetters()` / `parseTypoLine()` 为准（`:48-76`）：去行尾 `\r` 与空格、跳过空行与 `#` 开头的行、按第一个 `\t` 拆两列、两列都只收非空 `a–z`；不合格计坏行。`tools/learn_report.*` 不 include `tools/typos.cpp`，按同口径各写一份。
- 基线：`./scripts/build.sh` 通过；`bash scripts/check-cli-selftest.sh` 末行 `total=40 pass=40 fail=0`；`bash scripts/check-deb.sh build/huixin-ime_0.4.11_amd64.deb` 末行 `total=40 pass=40 fail=0`。

## 要做

1. `Options` 加 `bool typos = false;`。`parseArgs()` 认精确字面量 `--typos`（`--typos=1` 仍是 `不认识的选项` 退 2）。
2. 互斥：`--typos` 与下列任一同时出现 → `ParseStatus::Error`，退 2，stderr 第一行 `huixin-learn-report: --typos 不能与 <选项> 同用`（`<选项>` 分别写 `--suppressed` / `--pattern`（含位置参数写法）/ `--source` / `--since` / `--scope`（显式写了 `--scope global`、`--scope=global` 也算）/ `--app` / `--html`（含 `--html=`）），后接 `helpText()`。多组同用时报告其中任一组即可，但消息必须形如上面那一行。`--scope` 要另记「是否显式写过」（默认值不算）。`--json` / `--tsv` / `--quiet` / `--limit` / `--dir` / `--data-dir` 与 `--typos` 可同用。
3. `--typos` 的数据源固定为 `<root>/learning/typos.tsv`（`root` 走 `resolveDataRoot()`），整条路径不读 `weights.tsv`、不建 `GlobalLearner`、不写盘不建目录。`weights.tsv` 在不在都不影响 `--typos`。
   - 文件不存在（含 `root` 目录不存在）：当 0 条处理，退 0。
   - `root` 不是目录，或 `typos.tsv` 存在但读不了（权限、是目录等）：退 3，stderr 一行 `huixin-learn-report: 读不了敲错表 <路径>`（可再带原因）。
4. 输出格式（`n` 始终是全量合格条目数，`m` 是坏行数，都不受 `--limit` 影响；`--limit` 默认 20、`0` 不限，只截断列出的条目）：
   - 默认文本：首行 `敲错表: <typos 路径>`；无条目时次行打 `无条目`；有条目时次行表头 `from` 左对齐宽 22 再 `to`（可参照 `detail::putLeft` 的写法），每行条目 `from`（左对齐宽 22）+ `to`；末行 `total=<n> bad=<m>`。
   - `--quiet`：只输出一行 `total=<n> bad=<m>`（`--typos` 下优先于默认文本；与 `--tsv`、`--json` 同给时按下面格式走，不冲突）。
   - `--tsv`：无表头、无末行，每行 `from\tto`，只列前 `--limit` 条。
   - `--json`：`{"path":"<typos 路径>","entries":[{"from":"…","to":"…"},…],"total":<n>,"bad":<m>}` 加末尾换行；`entries` 只含前 `--limit` 条，`total` 仍为全量。
   - HTML 不支持（已由第 2 条互斥挡掉）。
5. `helpText()`：补一行 `--typos` 说明（写明改列用户敲错表、与筛选/HTML 选项不能同用）；首行说明可补「或敲错表」；`--selftest` 那行原样保留。`--version` 行为不变。
6. `selftest()` 新增 6 条断言（沿用 `Harness::check()` 与现有 `cli()` 调法），改后末行 `total=27 pass=27 fail=0`：
   - 在夹具根写 `learning/typos.tsv`（**不写** `weights.tsv`），内容恰为 `# c\n\nabc\tdef\nbadline\nxyz\tuvw\nabc\tghi\n`：`--typos --dir <root> --quiet` 输出恰 `total=3 bad=1\n`、退 0、stderr 空；
   - 同夹具 `--typos --dir <root> --json` 输出恰 `{"path":"<root>/learning/typos.tsv","entries":[{"from":"abc","to":"def"},{"from":"xyz","to":"uvw"},{"from":"abc","to":"ghi"}],"total":3,"bad":1}\n`、退 0（证明不依赖 `weights.tsv`、保留顺序与重复）；
   - 同夹具 `--typos --dir <root> --tsv --limit 2` 输出恰 `abc\tdef\nxyz\tuvw\n`、退 0、stderr 空；
   - 空根（目录存在、没有 `learning/typos.tsv`）：`--typos --dir <空根> --quiet` 输出恰 `total=0 bad=0\n`、退 0，且跑完 `learning/` 目录仍不存在；
   - `--typos --dir <root> --pattern nihao` 退 2、stdout 为空、stderr 首行是 `huixin-learn-report: --typos 不能与 --pattern 同用`；
   - `--typos --dir <root> --html <tmp>/r.html` 退 2、stdout 为空、`r.html` 未被创建。
7. `VERSION` 第三位 +1（`0.4.11` → `0.4.12`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只改 `tools/learn_report.h`、`tools/learn_report.cpp`、`VERSION`、`docs/verification/b283.md`；不改 `src/`、`data/`、`CMakeLists.txt`、`scripts/`、`tools/learn_report_probe.cpp`、`tools/typos.cpp` 与其它工具。
- 不新增外部依赖；`--typos` 路径不调用 `GlobalLearner`。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b283.md` 里不写家目录点目录绝对路径（CI lint 会查；`mktemp` / 夹具路径脱敏成 `<root>`、`<tmp>`），命令里的家目录写 `$HOME`。

## 交付物

- `tools/learn_report.h` 与 `tools/learn_report.cpp` 的 `--typos` 实现、用法说明与 6 条新断言；`VERSION` 第三位 +1。
- `docs/verification/b283.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b283.md`、`tools/learn_report.h`、`tools/learn_report.cpp`）；
  - `cat VERSION` 与 `./build/huixin-learn-report --help` 全文（含 `--typos` 新行）；
  - 夹具（`# c\n\nabc\tdef\nbadline\nxyz\tuvw\nabc\tghi\n`，只有 `typos.tsv`、没有 `weights.tsv`）上逐条原始输出与 rc：`--typos`（默认文本）、`--typos --quiet`、`--typos --tsv`、`--typos --tsv --limit 2`、`--typos --json`、`--typos --json --limit 1`、拆掉 `<root>` 后 `--typos --quiet`（期望 `total=0 bad=0` 退 0 且不建 `learning/`）；
  - 互斥逐条：`--typos --suppressed`、`--typos nihao`、`--typos --source user`、`--typos --since 2026-01-01`、`--typos --scope global`、`--typos --app editor`、`--typos --html <tmp>/r.html` 各自 rc=2 与 stderr 首行，并 `ls <tmp>` 证明 `r.html` 不存在；
  - `--typos --version` 或 `--version --json` 输出与改动前一致（贴一行）；
  - `./build/huixin-learn-report --selftest` 末行 `total=27 pass=27 fail=0` 并贴新增 6 条断言那几行 PASS；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.4.12_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.4.12_amd64.deb` 末行 `total=40 pass=40 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=40 pass=40 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–7。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 10 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b283.md` 骨架**（节标题 + 口径写满），再改 `tools/learn_report.h` / `tools/learn_report.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
