# 任务：huixin-doctor 加 `--json` 输出（task-b145，Closes #807）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-doctor` 已有三档文本输出与 `--tsv`（b125 / b126 / b131），但脚本想消费诊断结果只能切制表符。
`huixin-learn-report` 刚补了 `--json`（b143），doctor 缺同口径的机器可读输出。本单只动
`tools/doctor.h`、`tools/doctor_probe.cpp`、`docs/verification/b145.md`，不动引擎、不升 VERSION。

## 已核实事实

以下均在 `origin/main 6453fef`（`VERSION=0.3.39`）上 `./scripts/build.sh` 后复现。

- `tools/doctor.h:54-60`：`Options` 只有 `std::string dir;` 与 `bool tsv = false;`；
  `parseArgs()` 在 `:74`，只认 `--dir` / `--dir=` / `--tsv` / `-h|--help`，其余 `-` 开头报
  `不认识的选项: <arg>`、非选项报 `多余的参数: <arg>`，均 `ParseStatus::Error`；
  `helpText()` 在 `:64-72`，列出 `--dir`、`--tsv`、`-h`，`--tsv` 行写「制表符输出，每行 节/项\t状态\t值 三列」。
- `writeRows()` 在 `:388`，签名 `writeRows(const std::vector<Row> &rows, bool tsv, std::ostream &out)`；
  `--tsv` 每行 `statusName(row.status) << '\t' << row.section << '/' << row.item << '\t' << row.value << '\n'`；
  文本模式按节对齐列、节间空行。`Row` 在 `:48-53`：`section` / `status` / `item` / `value`。
- `run()` 在 `:598`：先解析参数（`Help` 打帮助退 0，`Error` 打 `huixin-doctor: <error>` + 帮助退 2），
  再跑 `checkRoot` / `checkLearning` / `checkDictionaries` / `checkEngine` / `checkConfig`，
  数 `okCount/warnCount/failCount`（只数事实行，不含建议节与结论行，`:631-645`），
  追加 `detail::buildAdvice(rows, root)`（`:646`，无 warn/fail 时给一行 `建议/无/ok`），
  追加 `结论/总览` 行（`:650`，值 `ok=N warn=N fail=N`），然后 `writeRows(rows, options.tsv, out);`（`:651`），
  最后按 `failCount>0 ? 4 : (warnCount>0 ? 3 : 0)` 返回。
- `tools/doctor_probe.cpp` 现有 52 条断言（`./build/huixin-doctor-probe | tail -1` 为 `total=52 pass=52 fail=0`），
  通过 `runDoctor(args)` 调 `run()`，夹具在 `build/doctor-probe-*`；有 SHA-256 快照比对只读性。
- `tools/learn_report.h:183-215` 的 `detail::escapeJson()` 是现成口径：`"`→`\"`、`\`→`\\`、
  `\n`→`\n`、`\t`→`\t`，其余 0x00–0x1f 写 `\u00XX`（大写十六进制），UTF-8 其余字节原样；
  `writeJson()` 在 `:480` 附近用 `o << "{\"key\":\"" << escapeJson(...)` 手拼，不引外部库。
  doctor.h 目前没有 JSON 转义函数。
- 现状实测（红的）：

  ```text
  $ ./build/huixin-doctor --json
  huixin-doctor: 不认识的选项: --json
  用法: huixin-doctor [选项]
  ...
  rc=2
  ```

- 版本说明：本单只动 `tools/` 与 `docs/verification/`，不是 `src/`/`data/`/`CMakeLists.txt`，
  按 `docs/VERSIONING.md` 不升 `VERSION`。

## 要做

1. `tools/doctor.h`：
   - `Options` 加 `bool json = false;`；
   - `helpText()` 补 `--json` 一行（说明输出固定字段的 JSON，与 `--tsv` 不能同用）；
   - `parseArgs()` 认 `--json`；`--json` 与 `--tsv` 同时出现报
     `ParseStatus::Error`（错误文案形如 `--json 与 --tsv 不能同时使用`），仍退 2；
   - 新增 `detail::escapeJson(std::string_view)`，规则与 `tools/learn_report.h` 一致
     （`"`、`\`、`\n`、`\t`、其余 0x00–0x1f → `\u00XX` 大写，其余字节原样）；
   - 新增 `detail::writeJson(const std::vector<Row> &rows, std::size_t okCount,
     std::size_t warnCount, std::size_t failCount, Status overall, std::ostream &out)`：
     输出**一行** JSON 对象加 `\n`，顶层字段**固定有序**：
     `{"status":"ok|warn|fail","ok":N,"warn":N,"fail":N,"rows":[...]}`；
     `rows` 数组每项字段**固定有序**且各 4 个：
     `{"section":"...","item":"...","status":"ok|warn|fail","value":"..."}`；
     字符串全过 `escapeJson`；不输出空格分隔的缩进；不引入外部 JSON 库。
   - `run()` 在参数解析成功后照旧算 `okCount/warnCount/failCount` / `advice` / `结论` 行；
     输出分支三选一：`options.json` → `detail::writeJson(rows, okCount, warnCount, failCount,
     overall, out)`；否则 `writeRows(rows, options.tsv, out)`。退出码与只读语义**一律不变**。
2. `tools/doctor_probe.cpp`：原有 52 条断言一条不改，新增：
   - `parseArgs` 认 `--json`；`--json --tsv` 与 `--tsv --json` 均报错；`--json --help` 仍走帮助；
   - 空数据根 / 满夹具 / 坏行夹具上 `run({"--dir", <fixture>, "--json"})`：
     - 输出恰好一行（末尾有 `\n`，中间无换行，除非转义后的 `\n` 两字符）；
     - 首尾是 `{` `}`，字段序为 `status`、`ok`、`warn`、`fail`、`rows`；
     - `status` 与退出码、三计数与文本模式（`--tsv` 行数/状态数）一致，`rows` 条数与 `--tsv` 行数相等，
       每项字段序为 `section`、`item`、`status`、`value`，建议行与结论行都在；
     - 每个 `status` 字段在三档枚举内；`value` 里若含引号/反斜杠/换行/制表符/控制字符，均按口径转义
       （可另用构造的 `Row` 直接调 `detail::writeJson` 断言转义，含 `\u0001` 这类控制字节）；
     - 读后夹具 SHA-256 与读前一致。
3. 不改 `src/`、`data/`、`CMakeLists.txt`，不升 `VERSION`。项目里不出现任何代理/IDE 工具名。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/doctor.{h,cpp}`、`tools/doctor_probe.cpp`、`docs/verification/b145.md` 之外的文件；
  特别是不改 `tools/learn_report.h`、`CMakeLists.txt`、`VERSION`。
- 不改文本模式与 `--tsv` 的输出内容、不改退出码含义、不改任何检查项（`checkRoot` 等）。
- 不为了测试碰 `~/.local/share/huixin`、`~/.config/fcitx5/` 或用户真实配置；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径（脱敏写 `~/…`）。

## 交付物

- `tools/doctor.h`、`tools/doctor_probe.cpp` 的改动。
- `docs/verification/b145.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./build/huixin-doctor-probe | tail -3` 与 `grep -c FAIL` 输出；
  - 空数据根（`build/doctor-probe-empty`）上 `./build/huixin-doctor --dir ... --json` 的完整一行，
    以及 `python3 -m json.tool` 解析成功后的头部；
  - 坏行夹具（`build/doctor-probe-bad`）或满夹具上 `--json` 计数与 `--tsv` 行数/状态计数对照的原始输出；
  - `./build/huixin-doctor --json --tsv` 的报错与 `rc`；`./build/huixin-doctor --help` 含 `--json` 的行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 3 次。**第 3 次 Bash 之前先建 `docs/verification/b145.md` 骨架**（节标题 + 口径写满），
**第 8 轮之前必须改过 `tools/doctor.h`**。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
