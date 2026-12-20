# 任务：b276——huixin-import 导入源敲错表 user-typos.tsv（task-b276，Closes #1219）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-import` 迁移旧输入法数据时只导 `user-choices.tsv` 与 `user-ngram.tsv`，源目录里的 `user-typos.tsv`（敲的→要的→次数）整个漏掉，用户的敲错表迁不过来。本单只给 `huixin-import` 补这一份表的导入与合并，不改引擎与其它工具。

## 已核实事实

- 开工先 `cat VERSION` 现读（`origin/main` 上是 `0.4.4`），**在其基础上第三位 +1**，不要照抄示例号。
- `tools/import_core.h:12-39`：`ImportOptions{from,to,replace,dryRun}`、`ImportResult{choices,words,ngram,badLines,ngramBadLines,wroteWeights,wroteNgram}`、`runImport(options,result,error)`。`tools/import_core.cpp` 现在只读 `<from>/user-choices.tsv`（缺文件直接 `error="读不到 user-choices.tsv"` 返回 false）与 `<from>/user-ngram.tsv`（可选），产物只有 `<to>/learning/weights.tsv` 与 `ngram.tsv`；`--replace` 只决定是否覆盖已存在的 `weights.tsv`/`ngram.tsv`。
- `tools/import.cpp:38-45` `printUsage()`，`:122-141` 是文本与 `--json` 计数输出；自检里写死了旧的输出行（第 343-344、366-370、401-402、428-429、492-493 行附近），加了新字段后**必须逐处更新**，全文件搜 `ngram_bad_lines=` 和 `"ngram_bad_lines"` 别漏。
- 源敲错表实况：`~/.local/share/qingjian/learning/user-typos.tsv` 共 39 行 = 1 行 `#` 注释 + 38 条映射，列是 `from<TAB>to<TAB>次数`（如 `dogn<TAB>dong<TAB>4`）。`huixin-import --from ~/.local/share/qingjian/learning --to <tmp> --json` 现状输出 `{"weights":2172,...,"ngram":4248,"ngram_bad_lines":0}`，目标根只有 `weights.tsv` 与 `ngram.tsv`，没有 `learning/typos.tsv`。
- 会心用户敲错表格式由 `Corrector::parseTypoLine()`（`src/core/correction.cpp:104-121`）定死：去掉行尾 `\r` 与空格，空行与 `#` 开头跳过，按第一个 `\t` 拆两列，两列都只收**非空 `a–z`**；`isLetters()` 在 `:91-101`。`Corrector::reload()`（`:1027-1029`）先读系统表再读 `<数据根>/learning/typos.tsv`，同 `from` 用户表覆盖系统表。目标根 `<to>` 就是数据根，探针侧对应 `XDG_DATA_HOME=<to 的上一级>`（`<to>/learning/typos.tsv`）。
- 端到端判据（已在 `origin/main` 0.4.4 二进制上复现）：
  - 空数据根：`XDG_DATA_HOME=<空根> ./build/huixin-probe --keys xi | head -1` → `0	系	correction=false	rule=-	source=xi`；
  - 仅放 `<数据根>/learning/typos.tsv` 写 `xi	xu` 后：`0	需	correction=true	rule=typo	source=xu`。

## 要做

1. `tools/import_core.h` / `tools/import_core.cpp` 增加源敲错表导入：
   - 读 `<from>/user-typos.tsv`；**文件不存在或打不开不算错**，四项计数都 0，其余照常。每行去行尾 `\r`，空行与 `#` 开头跳过，按 `\t` 拆列；`fields.size() < 3`、`from`/`to` 不是非空 `a–z`、`fields[2]` 不是正整数 → `typosBadLines++` 并跳过。合法行计 `typos`（去重前先按 `from` 去重：同 `from` 只留次数最大的一条，次数相同留先出现的）。
   - 合并写 `<to>/learning/typos.tsv`：目标文件已存在时先按 `parseTypoLine()` 同口径（去行尾 `\r` 与空格、跳过空行与 `#`、按第一个 `\t` 拆两列、两列非空 `a–z`）收集已有 `from` 集合，**原文件字节一字不改**；源里 `from` 已在目标表 → 计入 `typosSkipped`、不覆盖不重复追加；否则在文件末尾追加 `from<TAB>to\n`（原文件非空且结尾没有 `\n` 时先补一个 `\n`），计入 `typosAdded`。追加顺序按 `from` 字典序（可用 `std::map`）。
   - 写盘用同目录临时文件 + rename 覆盖；失败返回 false 且 `error` 写「写不了敲错表: <路径>」；成功或失败都不许在 `learning/` 留临时文件。目标表没有新条目且文件不存在时**不建目录、不写空文件**（`wroteTypos=false`）。`--replace` **只**影响 `weights.tsv`/`ngram.tsv`，敲错表永远只合并、不删原有条目。
   - `ImportResult` 增加 `typos`、`typosAdded`、`typosSkipped`、`typosBadLines`、`wroteTypos`；`dryRun` 只统计、不建目录、不写盘（此时 `typosAdded=0`、`typosSkipped=typos`，与现有 `weights`/`weights_skipped` 口径一致）。注意：即使 `user-choices.tsv` 零行导致不写 `weights.tsv`，只要敲错表有新条目也要照写 `learning/typos.tsv`（现在整段写盘在 `if (!rows.empty())` 里，别把敲错表写盘也圈进去）。
2. `tools/import.cpp` 输出与帮助：
   - 文本行在现有字段后追加 ` typos=<typos> typos_added=<typosAdded> typos_skipped=<typosSkipped> typos_bad_lines=<typosBadLines>`；`--json` 追加 `,"typos":N,"typos_added":N,"typos_skipped":N,"typos_bad_lines":N`。原有字段顺序与文案不动。
   - `printUsage()` 补一句说明：同时把源 `user-typos.tsv` 合并进 `<to>/learning/typos.tsv`，`--replace` 只作用于权重与 ngram。首行 `用法: huixin-import …` 不变（自检 grep 它）。
   - 自检旧断言里的期望字符串全部补上四个新字段（全 0），存量用例继续全过。
3. `tools/import.cpp` `--selftest` 新增断言（各自算进 `total`/末行 `total=N pass=N fail=0`），至少覆盖：
   - 缺 `user-typos.tsv`：`typos=0 typos_added=0 typos_skipped=0 typos_bad_lines=0`，退 0；
   - 3 列合法行导入后 `<to>/learning/typos.tsv` 逐行等于期望（`from\tto`，无次数列）；源内有重复 `from` 时取次数大的那条、次数相同取先出现；
   - 坏行（列数不足、`from`/`to` 非字母或为空、次数为 0 或非数字）只进 `typos_bad_lines`；
   - 目标表已有 `xi\txu` 加注释行：再导入含 `xi\txu` 与 `ab\tba` 的源，追加后 `xi` 那行字节不变、`ab` 追加在末尾、`typos_skipped=1`、`typos_added=1`；原文件结尾无 `\n` 时也能正确追加；
   - 仅有敲错表（`user-choices.tsv` 空文件）时 `weights=0 weights_skipped=0` 且 `learning/typos.tsv` 写出、`wroteTypos=true` 的可见证据；
   - `--dry-run`：目标目录不存在、不创建任何文件；
   - `--replace` 带敲错表：原有 `typos.tsv` 行不被清掉，只追加新 `from`；
   - 写完后 `learning/` 下无 `.tmp` 残留。
4. 端到端（写进验收文档）：
   - 真实源数据：`./build/huixin-import --from ~/.local/share/qingjian/learning --to <tmp>/huixin --json`（`<tmp>` 用 `/tmp/hx-b276-data`，dry-run 一次 + 真写一次），真写后 `typos=38 typos_added=38 typos_bad_lines=0`，`wc -l <tmp>/huixin/learning/typos.tsv` 为 38，`head -3` 与 `tail -2` 原样贴；
   - 探针链路：`/tmp/hx-b276-src` 放空 `user-choices.tsv` 与真实 `user-typos.tsv` 的副本，`huixin-import --from /tmp/hx-b276-src --to /tmp/hx-b276-root/huixin` 后 `XDG_DATA_HOME=/tmp/hx-b276-root ./build/huixin-probe --keys xi | head -2` 首行必须是 `0	需	correction=true	rule=typo	source=xu`；对照组 `XDG_DATA_HOME=/tmp/hx-b276-none ./build/huixin-probe --keys xi | head -1` 为 `0	系	correction=false	rule=-	source=xi`。
5. 回归：`./scripts/build.sh`、`./scripts/build.sh --deb`、`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb | tail -1`、`bash scripts/check-cli-selftest.sh | tail -1`、`./build/huixin-import --selftest | tail -1`、`./build/huixin-probe --selftest | tail -1`、`git diff --check` 无输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`tools/typos.cpp`、`tools/sync.cpp`、`tools/dict.cpp`；不改 `weights.tsv`/`ngram.tsv` 的现有导入行为与 `--replace` 语义；不加外部依赖。
- 文档里不写家目录点目录的绝对路径（CI lint 只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`，其它路径与 `/tmp/hx-*` 一律写成 `<tmp>` 或相对路径）；不出现代理/IDE 工具名。
- 不碰真机桌面、`~/.config/fcitx5/`；不跑 `fcitx5` / `dpkg` / `apt` / `systemctl`。

## 交付物

- 改 `tools/import_core.h`、`tools/import_core.cpp`、`tools/import.cpp`、`VERSION`（第三位 +1）。
- `docs/verification/b276.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat` 与 `cat VERSION`；
  - `./build/huixin-import --selftest` 末 8 行（含新增断言）；
  - 真实源数据 dry-run 与真写两次 `--json` 输出、`wc -l`、`head -3`、`tail -2`（路径脱敏成 `<tmp>`）；
  - 探针对照两段原始首行（`xi` 有/无敲错表）；
  - 一只含注释与已有 `xi	xu` 的目标表做合并的 `head`/`wc -l` 原始输出（脱敏路径）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 产物路径、`check-deb.sh` 与 `check-cli-selftest.sh` 的末行、`./build/huixin-probe --selftest | tail -1`、`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b276.md` 骨架**（节标题 + 口径写满），
再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
