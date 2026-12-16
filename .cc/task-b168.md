# 任务：huixin-settings phrase add/del 加 `--json`（task-b168，Closes #875）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`phrase list / export / import` 已能打单行 JSON，但两个会改盘的子命令 `phrase add` 与 `phrase del` 成功时 stdout 为空，脚本拿不到结构化回执。本单给这两个子命令补 `--json`，只改 `tools/settings.cpp` 与 `docs/verification/b168.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main a191396`（`VERSION=0.3.39`）上核对。

- `tools/settings.cpp:438-457` `int phraseAdd(const std::string &path, const std::string &key, const std::string &text, std::ostream &err)`：
  `validPhraseKey` / `validPhraseText` 不过 → `err << reason` 退 1；`readPhraseDocument` 失败 → `err` 退 1；
  `doc.lines.push_back(key + '\t' + text)`、`doc.finalNewline = true`；`writePhraseDocument` 失败 → `err` 退 1；
  成功 `return kExitOk`，**全程不写 stdout**。
- `tools/settings.cpp:459-497` `int phraseDel(path, key, text, std::ostream &err)`：参数校验同上；
  `!doc.exists` → `err << "短语表不存在: " << path` 退 1；循环删掉所有 `lineKey == key && lineText == text`
  的行并计数 `removed`（`std::size_t`）；`removed == 0` → `err << "没有匹配的短语: " << key << '\t' << text`
  退 1；写盘失败退 1；成功退 0，**全程不写 stdout**。
- `tools/settings.cpp:3978-3988` `runPhrase` 的 `add || del` 分支：`if (argc != 5) { usage(std::cerr); return kExitUsage; }`，
  然后 `phraseAdd(path, argv[3], argv[4], std::cerr)` / `phraseDel(...)`。所以 `phrase add kx 内容 --json`（argc=6）现在打 usage、退 2。
- `tools/settings.cpp:3891-3892` `usage()` 两行：`  phrase add <缩写> <内容>` / `  phrase del <缩写> <内容>`；
  说明区 `:3931-3934`：`phrase list --json …`、`phrase export --json …`、`phrase import --json …`、`phrase export 写出头行…`；
  `phrase add --json` / `phrase del --json` 两条说明尚未出现。
- `tools/settings.cpp:39-42` 退出码：`kExitOk=0`、`kExitFail=1`、`kExitUsage=2`、`kExitNotFound=4`。
- `tools/settings.cpp:868` `void writeJsonString(std::string_view text, std::ostream &out)`（`"`/`\` 转义、`<0x20` 转 `\u00xx`、UTF-8 原样）；
  现有 `--json` 都是单行、末尾一个 `\n`、不缩进、键序固定（见 `:3931-3934` 说明）。
- `tools/settings.cpp` 现有 `phraseAdd` / `phraseDel` 调用点：`:2265`、`:2271`、`:2286`、`:2292`、`:2735`、`:2736`、`:3594`、`:3595`（自检）、
  `:3984`、`:3986`（`runPhrase`）。
- 自检最后一项在 `:3770-3875`（`// 52. learn drop/undo --json …`），其后 `:3877` `std::filesystem::remove_all(home, ec)`、
  `:3878` 打 `total=`/`pass=`/`fail=` 并返回。加一项后 `total` 应为 54。
- 现状实测（本机 `build/huixin-settings`）：
  - `./build/huixin-settings --selftest | tail -1` → `total=53 pass=53 fail=0`；
  - `XDG_CONFIG_HOME=<临时目录> ./build/huixin-settings phrase add kx 内容 --json` → 打 usage、`rc=2`；
  - 文本 `phrase add kx 内容` → 无输出、`rc=0`，`phrase list` 有 `kx\t内容`；
  - `phrase del kx 内容 --json` → 打 usage、`rc=2`。

## 要做

1. `phraseAdd`、`phraseDel` 签名改为 `(const std::string &path, const std::string &key, const std::string &text,
   std::ostream &out, std::ostream &err, bool json = false)`，并同步改上面 10 处调用点（文本模式不写 `out`，
   自检旧调用传一个不被断言的流即可，如 `std::cout` 或局部 `std::ostringstream`）。
2. `runPhrase` 的 `add || del` 分支改成解析 `cmdIndex + 1` 起的参数，规则与 `learn drop` 的 `--json` 一致：
   `--json` 是布尔项、无值、可重复，可出现在两个位置参数之前/中间/之后，不消耗下一个参数；
   恰好两个位置参数，多一个、少一个打 usage 退 2（stdout 为空）；未知 `--xxx` 先打 stderr `未知参数: <arg>`
   再 usage 退 2；`phrase --json add …` / `phrase --json del …` 行为不变，仍 usage 退 2（`leadingJson` 不用于 add/del）。
3. 带 `--json` 成功时 stdout 打**单行** JSON（末尾一个 `\n`、不缩进、键序固定；字符串走 `writeJsonString`）：
   - `phrase add --json`：`{"key":"…","text":"…","added":1}`；
   - `phrase del --json`：`{"key":"…","text":"…","removed":N}`，`N` 为删掉的行数（≥1，重复行全删时 N 可大于 1）。
4. 退出码与错误路径不变：参数校验失败 / 读失败 / 写失败 / del 没匹配 → 退 1 且 stderr 原句、stdout 为空；
   del 短语表不存在 → stderr `短语表不存在: <path>`、退 1、stdout 为空；用法错误退 2、stdout 为空。
   `--json` 不改变磁盘副作用：add 仍追加一行，del 仍删掉全部匹配行重写文件。
5. 不带 `--json` 时 stdout 仍为空，stderr 与退出码一字节不变。
6. `usage()`：`:3891` 改 ``  phrase add <缩写> <内容> [--json]``、`:3892` 改 ``  phrase del <缩写> <内容> [--json]``；
   说明区在 `:3933` 之后加两行：`phrase add --json 输出单行 JSON，含 key、text、added；`、
   `phrase del --json 输出单行 JSON，含 key、text、removed；`。
7. 自检加第 53 项（第 52 项之后、`remove_all` 之前），用独立夹具目录 `home + "/phrase-add-del-json"`（别复用其它项的
   `phrases` 路径、不改旧断言），断言：
   - `phraseAdd(..., true)` 成功输出 `{"key":"waijian","text":"外检","added":1}\n`、退 0，文本模式 stdout 为空，两者文件各多一行；
   - 带引号/反斜杠的内容（如 `a"b\c`）JSON 里正确转义为 `"text":"a\"b\\c"`；
   - 非法 key 或空内容：`--json` 模式 stdout 为空、stderr 非空、退 1；
   - `phraseDel(..., true)` 命中输出 `{"key":"…","text":"…","removed":1}\n`、退 0 且该行被删；重复两行夹具 → `removed:2`；
     再删同一条 → stdout 为空、stderr 原句、退 1；被删光的文件保留其余行；
   - 短语表不存在时 `phraseDel(..., true)` → stdout 为空、stderr `短语表不存在: <path>`、退 1；
   - 文本模式 `phraseDel` 成功 stdout 为空、退 0。
8. 只改 `tools/settings.cpp` 与 `docs/verification/b168.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径（命令写 `$HOME`，输出脱敏成 `~`）。

## 交付物

- `tools/settings.cpp` 上述改动。
- `docs/verification/b168.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-settings --selftest | tail -1`（应 `total=54 pass=54 fail=0`）与新增项的 `PASS` 行；
  - 临时夹具上的 `phrase add --json` / `phrase del --json` 成功、重复行、没匹配、表不存在、文本模式原始输出（含 `rc=`）；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_0.3.39_amd64.deb` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b168.md` 骨架，第 8 次之前改过 `tools/settings.cpp`。
禁止仓库外一次性脚本。

**第 10 分钟前先建 `docs/verification/b168.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
