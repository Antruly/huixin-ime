# 任务：b278——huixin-typos 增加 prune 子命令：清理坏行与重复条目（task-b278，Closes #1225）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-typos`（b275）已有 `list / add / remove`，`list` 能报 `bad=<n>`，`huixin-doctor`（b277）也会对 `learning/typos.tsv` 的坏行给 warn，但没有任何命令能把坏行清掉；同一 `from` 被多次 `add` 或手工编辑留下的重复条目也只能逐条 `remove` 重加。本单给 `huixin-typos` 补 `prune`：一次清掉坏行、把同 `from` 的重复收敛成一条（保留最后一条），注释与空行原样保留，无改动不写盘。只改 `tools/typos.cpp`。

## 已核实事实

- 开工先 `cat VERSION` 现读（`origin/main` 上是 `0.4.6`），**在其基础上第三位 +1**，不要照抄示例号。
- `tools/typos.cpp` 现有结构：`usage()` 在 `:31-42`；`isLetters()` 与 `parseTypoLine()` 在 `:46-75`（`LineKind{Skip,Bad,Entry}`，去行尾 `\r` 与空格、跳过空行与 `#`、按第一个 `\t` 拆两列、两列都只收非空 `a–z`）；`struct Document{lines, finalNewline, exists}` 在 `:77-82`；`readDocument()` 在 `:84-116`（缺文件不算错，`exists=false`）；`writeDocumentAtomic()` 在 `:118-206`（同目录 `mkstemp` + `rename`，保留原文件权限位，失败清理临时文件）；`typosList()` `:208`、`typosAdd()` `:257`、`typosRemove()` `:322`、`resolvePath()` `:373`、`selftest()` `:444`、`main()` `:730`（子命令分发 `list` `:790`、`add` `:797`、`remove` `:804`）。
- `main()` 在 `:761-789` 已统一摘掉 `--json` 与 `--data-dir`（两种写法），`args` 里只剩位置参数；子命令目前见未知命令落 `usage(std::cerr)` 退 `kExitUsage=2`。退出码常量 `:24-27`：`0 成功 / 1 IO / 2 用法 / 4 找不到条目`。
- `readDocument()` 读到的 `Document.lines` 不含行尾 `\n`；`writeDocumentAtomic()` 按 `doc.lines` 逐行用 `\n` 连接、`doc.finalNewline` 决定末尾是否补 `\n`。原文件没有末尾换行时 `finalNewline=false`。
- 现状自检基线：`./build/huixin-typos --selftest | tail -1` 是 `total=13 pass=13 fail=0`；`bash scripts/check-cli-selftest.sh | tail -1` 是 `total=40 pass=40 fail=0`。自检里已有 `readAll()`、`writeAll()`、`hasTempLeftover()` 辅助函数（`:410-441`）可直接复用。
- `writing` 口径：`typosAdd` 同 `from` 原地改值时会把该 `from` 的每一行都改成同一行（不合并重复行）；引擎 `Corrector::reload()` 读用户表按行追加、后出现的同 `from` 覆盖先出现的——所以 `prune` 保留**最后一次出现**的条目与运行时生效值一致。

## 要做

1. `tools/typos.cpp` 新增 `int typosPrune(const std::string &path, std::ostream &out, std::ostream &err, bool json)`：
   - 复用 `readDocument()`；文件不存在时按成功处理（`changed=false`、三项计数全 0、`total=0`），**不建目录不写盘**；读失败走 `kExitFail`。
   - 遍历 `doc.lines` 分类：`Skip` 行（空行、`#` 注释）原样保留在原位置；`Bad` 行丢弃并计 `badRemoved`；`Entry` 行里同一个 `from` 只保留**最后一次出现**那一行（位置也在最后一次出现处，原始行文本不动），此前同 `from` 的行丢弃并计 `dupRemoved`。
   - `badRemoved==0 && dupRemoved==0` 时 `changed=false`，**不调用 `writeDocumentAtomic()`**，原文件逐字节不变；否则调用 `writeDocumentAtomic()` 一次写完（`finalNewline` 沿用原值：原文件无末尾换行时清掉尾行后也不凭空补 `\n`）。
   - 输出：文本 `changed=<0|1> bad_removed=<N> dup_removed=<N> total=<N>\n`；`--json` 为 `{"path":"…","changed":true|false,"bad_removed":N,"dup_removed":N,"total":N}\n`（`path` 用 `writeJsonString` 转义；`total` 是清理后剩余合法条目数）。
2. `usage()` 补一行 `prune [--json]` 说明（清掉坏行与重复 `from`、保留最后一条、无改动不写盘），原有子命令行与退出码说明不动。
3. `main()` 分发：`command == "prune"` 时要求 `args` 为空（多给参数退 `kExitUsage`），调 `typosPrune(path, std::cout, std::cerr, json)`。
4. `selftest()` 新增断言（沿用 `harness.check()` 风格，计入 `total`/末行 `total=N pass=N fail=0`），至少覆盖：
   - 缺文件 prune 文本：rc=0、输出 `changed=0 bad_removed=0 dup_removed=0 total=0\n`、`err` 空、目录未被创建；
   - 坏行与重复夹具：文件内容
     ```
     # 注释
     nihoa\tnihao
     坏行没有制表符
     alpha\tbeta

     nihoa\tnihao2
     bad\tBad!
     ```
     prune 后逐字节等于 `# 注释\nalpha\tbeta\n\nnihoa\tnihao2\n`，rc=0，文本 `changed=1 bad_removed=2 dup_removed=1 total=2\n`，`learning/` 下无 `.tmp` 残留；
   - 无改动夹具（只有注释/空行/一条合法条目）：rc=0、`changed=0 bad_removed=0 dup_removed=0 total=1`、文件字节与运行前完全相同；
   - `--json` 形状：对坏行夹具断言整行 JSON（含 `path`、`changed`、`bad_removed`、`dup_removed`、`total`）；
   - 原文件末尾无换行（如 `alpha\tbeta\n坏行没有制表符`）时清理后为 `alpha\tbeta`（不补 `\n`）、`bad_removed=1`。
   原有 13 条断言必须继续全过；新增条数写进文档。
5. 端到端（写进验收文档）：在 `<tmp>` 下造夹具真跑 CLI，贴原始输出：
   - `./build/huixin-typos prune --data-dir <tmp>/data --json`（坏行+重复夹具）；
   - `./build/huixin-typos prune --data-dir <tmp>/data`（第二次，期望 `changed=0 …`）；
   - 清理后文件内容（`cat`，路径脱敏）；
   - 缺文件：`./build/huixin-typos prune --data-dir <tmp>/missing`，并 `test -d <tmp>/missing/learning` 确认未建目录；
   - `./build/huixin-typos prune --data-dir <tmp>/data extra; echo $?` 为 2。
6. 回归：`./scripts/build.sh`、`./scripts/build.sh --deb`、`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb | tail -1`、`bash scripts/check-cli-selftest.sh | tail -1`、`./build/huixin-typos --selftest | tail -1`、`./build/huixin-probe --selftest | tail -1`、`git diff --check` 无输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`tools/doctor.h`、`tools/import*`、`tools/sync.cpp`、`CMakeLists.txt`；不改 `list`/`add`/`remove` 的现有输出、退出码与对注释/空行/坏行的保留行为；不删 `prune` 之外的任何已有断言；不加外部依赖。
- 文档里不写家目录点目录的绝对路径（CI lint 只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`，其它路径与 `/tmp/<...>` 写成 `<tmp>` 或相对路径）；不出现代理/IDE 工具名。
- 不碰真机桌面、`~/.config/fcitx5/`；不跑 `fcitx5` / `dpkg` / `apt` / `systemctl`。

## 交付物

- 改 `tools/typos.cpp`、`VERSION`（第三位 +1）。
- `docs/verification/b278.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat` 与 `cat VERSION`；
  - `./build/huixin-typos --selftest | tail -10`（含新增断言行与末行 `total=`）；
  - 上面第 5 条五组 CLI 端到端原始输出（路径脱敏成 `<tmp>`）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 产物路径、`check-deb.sh` 与 `check-cli-selftest.sh` 末行、`./build/huixin-probe --selftest | tail -1`、`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–6 与验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b278.md` 骨架**（节标题 + 口径写满），
再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
