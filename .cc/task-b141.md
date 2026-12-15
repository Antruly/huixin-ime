# 任务：学习报告单文件 HTML 输出：`huixin-learn-report --html <文件>`（task-b141，Closes #792）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-learn-report` 只有纯文本表格与 `--tsv`，用户看「哪些词被提权、来源、时间」只能在终端里
读几十行。本单只给这一个工具加单文件离线 HTML 报告，不动引擎、不动学习数据。

## 已核实事实

以下均在本机 `origin/main e482bc0`（`VERSION=0.3.38`）上核实。

- 入口 `tools/learn_report.cpp:66-68`：`options.tsv` 为真走 `writeTsv(std::cout, selected)`，
  否则 `writeTable(std::cout, selected, options)`；数据根由 `resolveDataRoot(options)` 解析，
  `inspect(root)` 判 `Unreadable`（退 3）与 `Missing`（打印「没有学习数据」退 0）。
- 参数与输出都在头文件 `tools/learn_report.h`：
  - `struct Options`（:21）：`dir` / `limit=20` / `pattern` / `suppressed=false` / `tsv=false`；
  - `helpText()`（:148）、`parseArgs()`（:162，未知选项报「不认识的选项: …」退 2）、
    `resolveDataRoot()`（:237）、`select()`（:308）、`writeTable()`（:326）、`writeTsv()`（:358）。
  - 记录类型 `LearnedRecord` 来自 `src/core/global_learner.h`，字段
    `pattern target w nEff sessions source first last`（`writeTsv` 的 8 列即此序）。
- 现状实测（未改动代码就是红的）：

```text
$ ./build/huixin-learn-report-probe | tail -1
total=40 pass=40 fail=0

$ ./build/huixin-learn-report --html /tmp/x.html
huixin-learn-report: 不认识的选项: --html
用法: huixin-learn-report [选项] [键串]
...
rc=2
```

- 该工具与探针只链 core，不依赖 fcitx5；`CMakeLists.txt:285-298` 已把
  `tools/learn_report.cpp` / `tools/learn_report_probe.cpp` 列进构建，本单不新增源文件。
- 夹具现状：探针用 `build/learn-report-probe-fixture` 与 `build/learn-report-probe-empty`
  （`tools/learn_report_probe.cpp:414-415`），跑完清理。

## 要做

1. **参数**：`tools/learn_report.h` 的 `Options` 加 `std::string html;`；`parseArgs()` 认
   `--html <文件>` 与 `--html=<文件>`（空路径报错退 2）；与 `--tsv` 同时给报错退 2
   （错误信息写明二者不能同用）。`helpText()` 补这两行与「写不了报告文件退 3」。
2. **HTML 渲染**：在 `learn_report.h` 加 `writeHtml(std::ostream &out, const std::vector<LearnedRecord> &entries, const std::vector<LearnedRecord> &suppressed, const Options &options)`：
   - 输出完整单文件：`<!DOCTYPE html>`、`<meta charset="utf-8">`、`<style>` 内联样式；
     不许出现 `http://`、`https://`、`<script`、`<link`、外部字体或图片引用。
   - 两节：`正向权重`（`entries`）与 `抑制权重`（`suppressed`），各一张表，列序
     `pattern target w nEff sessions source first last`；`w` 与 `writeTable` 同格式（`%.4f`），
     数值列右对齐即可。
   - 所有文本字段做 HTML 转义：`&` `<` `>` `"` `'` 五个字符都转实体，目标文本里出现
     `<script>` 时输出里只能是 `&lt;script&gt;`。
   - 两节各按 `select()` 同口径受 `--pattern` 与 `--limit` 约束（`--suppressed` 不影响 HTML 两节都出）；
     报表头写数据根、`entries=<n>`、`suppressed=<n>`。
   - 写文件失败（打不开）时打印 `huixin-learn-report: 写不了报告: <路径>` 到 stderr 并退 3，
     不留下半截文件（先写同目录临时文件再 `std::filesystem::rename`，失败清掉临时文件）。
   - 只读：打开学习数据仍走现有 `GlobalLearner` 读路径，不 `flush()`、不建目录、不改 `weights.tsv`。
3. **入口**：`tools/learn_report.cpp` 在 `options.html` 非空时把两表（`learner.listEntries()` 与
   `learner.listSuppressions()`）经 `select()` 后交 `writeHtml` 写到文件，成功退 0；
   `Missing`（没有学习数据）时同样写出一个合法的空报告（两节各显示 `无条目`）并退 0。
4. **探针**：`tools/learn_report_probe.cpp` 增加断言（沿用现有 `check()` 风格，跑完删除夹具与报告文件）：
   - 解析 `--html out.html` 与 `--html=out.html`；`--html` 缺值报错；`--tsv --html x` 报错；
   - 夹具里放两条正向 + 一条抑制，其中一条目标文本含 `<script>alert(1)</script>` 与 `&`：
     报告含 `<!DOCTYPE html>`、两节标题、`entries=2`、`suppressed=1`，
     原文 `<script>` 不出现而 `&lt;script&gt;` 出现，`&` 转成 `&amp;`；
   - 报告文本里没有 `http://` 与 `https://`；
   - 写不了路径（指到已存在的目录或不可写目录）时 `writeHtml` 失败路径退 3；
   - 跑前跑后夹具数据根所有文件 sha256 不变、没有新建文件；空数据根生成报告含「无条目」。
   原有 40 条断言不许改期望。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不动 `src/`、`data/`、`CMakeLists.txt`、`VERSION`（本单是 tools/ 改动，不升版本号）、
  不改 `tests/` 与其它工具。
- 不引入第三方库、不联网、不在报告里引用外部资源。
- 不改 `writeTable` / `writeTsv` 的既有输出（逐字节不变）。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写家目录绝对路径（CI `lint` 会判红）；命令写 `$HOME/…`，输出里的路径改写成 `~/…`。

## 交付物

- `tools/learn_report.h`、`tools/learn_report.cpp`、`tools/learn_report_probe.cpp`。
- `docs/verification/b141.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - §2 改前红：`--html` 报「不认识的选项」原始输出 + `huixin-learn-report-probe` 基线 `total=40 pass=40 fail=0`；
  - §3 改后：夹具上 `--html` 生成报告、`grep -c` / `grep -o` 的转义与无外链原始行、`entries=/suppressed=` 行；
    冲突参数退 2、写不了退 3 的原始输出与 `echo $?`；夹具 sha256 跑前跑后两列；
    空数据根退 0 且含「无条目」；
  - `./build/huixin-learn-report-probe | tail -1`（新的 total/pass）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb | tail -1`、`./scripts/check-deb.sh … | tail -1`。
- `## 4. 结论` 一节逐条核对验收点，每条指到 §3 的具体输出行。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 3 次。

**第 3 次 Bash 之前先建 `docs/verification/b141.md` 骨架**（§2/§3/§4 标题与口径写满），
第 8 次 Bash 之前必须已经改过 `tools/learn_report.h` 与 `tools/learn_report.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
