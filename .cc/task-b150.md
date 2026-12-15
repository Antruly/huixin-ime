# 任务：huixin-learn-report 加 --source / --since 过滤（task-b150，Closes #821）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-learn-report` 已经支持 `--dir` / `--limit` / `--pattern` / `--suppressed` 与表格、TSV、JSON、HTML 四种输出，
但复核「某个来源学出来的词」（`select` / `sibling` / `retype` / `retract` / `assemble` / `import`）或
「最近几天新学的词」时只能整表倒出来自己 grep。M13 b96 学习可视化缺这两个筛选口。

## 已核实事实

以下均在 `origin/main 92126aa`（`VERSION=0.3.39`）上复现。

- `tools/learn_report.h:24` `struct Options`：现有字段 `dir / limit / pattern / suppressed / tsv / html / json`，没有来源与时间过滤。
- `tools/learn_report.h:236` 起 `parseArgs()`（`helpText()` 在 `:218`）：`--dir` / `--limit` / `--pattern` / `--html` 都有「空格」与「`=`」两种写法，
  缺值 / 空值的错误文案形如 `--dir 不能为空`、`--dir 缺值`；未知选项与多余位置参数都判 `ParseStatus::Error`。
- `tools/learn_report.h:409` `select()` 只按 `pattern` 与 `limit` 过滤，四种输出都调用它：
  `writeTable`、`writeTsv`、`writeJson`（`:474` 起，`select()` 在 `:500-501`）、`writeHtml`（`:510` 起，`select()` 在 `:514-515`）。
  把 `--source` / `--since` 也放进 `select()`，「四种输出都生效」就自动成立。
- `LearnedRecord` 字段：`pattern`、`target`、`w`、`nEff`、`sessions`、`source`、`first`、`last`；
  `last` 是 ISO 字符串 `YYYY-MM-DDTHH:MM:SS`（夹具：`2026-12-10T10:00:00`）。
- `tools/learn_report_probe.cpp:203` `writeFixture()`：夹具 5 条正向来源分别是
  `select`（zg/中国，last 2026-12-10）、`split`（zg/这个，2026-12-09）、`retype`（yg/因果，2026-12-08）、
  `select`（hao/好，2026-12-07）、`select`（shi/是，2026-12-06）；抑制 1 条 `suppress`（2026-12-11）。
- 现状探针：`./build/huixin-learn-report-probe | tail -1` = `total=75 pass=75 fail=0`。
- `tools/learn_report.h` 在 `tools/` 下，按 `scripts/check-delivery.sh` 的 version-bump 口径只动 `src/ data/ assets/icons/png/ CMakeLists.txt` 才升版本，本单不动 `VERSION`。

## 要做

1. `tools/learn_report.h` 的 `Options` 加 `std::string source;` 与 `std::string since;`，
   `parseArgs()` 加四个分支：`--source` / `--source=`、`--since` / `--since=`。
   - 缺值沿用 `valueOf` 的错误文案（`--source 缺值` / `--since 缺值`）；空串（`--source=`、`--since=`）报
     `--source 不能为空` / `--since 不能为空`，都返回 `ParseStatus::Error`（CLI 退出码 2，已有 main 处理）。
   - `--since` 的值必须恰好 10 个字符 `YYYY-MM-DD`（第 5、8 位是 `-`，其余是数字，且月 01–12、日 01–31），
     否则报 `--since 要 YYYY-MM-DD 日期: <值>` 并判 Error。
2. `select()` 加两条过滤，顺序放在现有 `pattern` 判断之后、`limit` 截断之前：
   - `!options.source.empty()` 时只留 `record.source == options.source`；
   - `!options.since.empty()` 时只留 `record.last.compare(0, 10, options.since) >= 0`（`last` 短于 10 字符则丢弃）。
   - 两条是交集；`limit` 截断在过滤之后（对被筛剩的条目计数）。
3. `helpText()` 补两行说明：`--source <名字>` 只看该来源、`--since <YYYY-MM-DD>` 只看 `last` 不早于该日的条目。
4. `tools/learn_report_probe.cpp` 在 `runListChecks()`（`:295` 附近）与 `runArgsChecks()`（`:421` 附近）补断言：
   - 夹具上 `--source select` 剩 3 条（zg/中国、hao/好、shi/是）、`--source split` 剩 1 条、不存在的来源 0 条；
   - `--since 2026-12-09` 剩 2 条（中国、这个）；`--since 2026-12-07` 剩 4 条；`--since 2026-12-11` 剩 0 条（正向表里没有 12-11）；
   - `--source select` 与 `--since 2026-12-08` 交集剩 1 条（中国；`好` 的 last 是 12-07，早于 12-08 被筛掉）；
   - `parseArgs`：空格与 `=` 两种写法都能解析；`--since 2026-12`、`--since 2026-13-01`、`--since`（缺值）、
     `--source=`（空串）四条都是 `ParseStatus::Error`；
   - 不给两个新开关时 `select()` 结果与改前条数一致（`--limit 0` 仍 5 条）；
   - 探针计数由 75 只增不减，末尾 `fail=0`。
5. 只动 `tools/learn_report.h`、`tools/learn_report_probe.cpp`、`docs/verification/b150.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、`tools/learn_report.cpp`（main 入口）、其它 `tools/*`。
- 不改四种输出的既有格式，不给默认（不带 `--source` / `--since`）输出加任何新字。
- 不为了测试写 `~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；夹具只落 `build/` 下并在探针末尾清掉；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （家目录一律写 `~/` 或相对 `build/` 路径）。

## 交付物

- `tools/learn_report.h` 与 `tools/learn_report_probe.cpp` 的改动。
- `docs/verification/b150.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 夹具根（`build/b150-root/learning/weights.tsv`，含 `select` / `split` / `retype` 与不同 `last` 日期）的
    构造方式与 2–3 行原文；
  - `./build/huixin-learn-report --dir build/b150-root --source select` 与加 `--tsv` 的原始输出；
  - `--since 2026-12-09` 与 `--source select --since 2026-12-08` 的表格与 `--tsv` 原始输出；
  - 不带过滤时 `--tsv` 与改前二进制（`cp build/huixin-learn-report build/huixin-learn-report-before`）的
    `cmp` 结论与 `sha256sum`；
  - `--json` 与 `--html build/b150-report.html` 各贴受过滤后的原始片段/计数行；
  - 非法输入四条（`--since 2026-12`、`--since 2026-13-01`、`--since` 缺值、`--source=`）的 `rc=` 与报错行；
  - `./build/huixin-learn-report-probe | tail -1`；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb | tail -1`、
    `./scripts/check-deb.sh build/huixin-ime_*.deb | tail -1`。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 3 次。**第 3 次 Bash 之前先建 `docs/verification/b150.md` 骨架**（节标题 + 口径写满），
**第 8 轮之前必须改过 `tools/learn_report.h`**。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
