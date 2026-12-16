# 任务：huixin-settings phrase export/import 加 `--json`（task-b165，Closes #866）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`phrase list --json` 已能换单行 JSON，但 `huixin-settings phrase export` 只打
`entries=N file=<绝对路径>`，`phrase import` 只打 `added=N skipped=N bad=N`，脚本要按行切。
本单给 `phrase export` / `phrase import` 补 `--json`，只改 `tools/settings.cpp` 与
`docs/verification/b165.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main d4d26dc`（`VERSION=0.3.39`）上复现。

- `tools/settings.cpp:512-564` `int phraseExport(const std::string &path, const std::string &file,
  std::ostream &out, std::ostream &err)`：读短语表（`readPhraseDocument` 失败打 stderr 退 1），
  收集可解析行写 `<file>.tmp` 再 rename（写不进/改名失败打 `写不进:` / `改名失败:` 退 1），
  最后 `out << "entries=" << rows.size() << " file=" << <绝对路径> << '\n'`，返回 `kExitOk`；
  `<文件>.tmp` 失败时清理临时文件。
- `tools/settings.cpp:568-661` `int phraseImport(const std::string &path, const std::string &file,
  std::ostream &out, std::ostream &err)`：文件不存在 `文件不存在: …` 退 1，读不了 `读不了: …`
  退 1，头行不是 `# huixin-phrases v1` 打 `头行不是 …` 退 `kExitUsage`（2）且不动盘；
  按 `(缩写, 内容)` 去重合并，注释与空行跳过，坏行计数 `bad`；`added > 0` 才写盘；
  最后 `out << "added=" << added << " skipped=" << skipped << " bad=" << bad << '\n'`，
  返回 `kExitOk`（`added=0` 也打印汇总）。
- `tools/settings.cpp:3555-3616` `runPhrase`：`:3560-3565` 先把命令前导的 `--json` 吃进
  `leadingJson` 并前移 `cmdIndex`；`:3568` 起 `list` 分支在尾部也识别 `--json`；
  `:3594-3603` `add` / `del` 仍要求 `argc == 5`；
  `:3604-3613` `export` / `import` 仍要求 `argc == 4`，固定用 `argv[3]` 当文件参数，
  不认识 `--json`（现状会走 `argc != 4` → usage 退 2）。现状实测（会红）：
  - `XDG_CONFIG_HOME=<夹具> ./build/huixin-settings phrase export out.txt --json` 打 usage 到
    stderr、`rc=2`；
  - `XDG_CONFIG_HOME=<夹具> ./build/huixin-settings phrase --json export out.txt` 打 usage、
    `rc=2`。
- 短语表路径由 `huixin::defaultPhrasesPath()` 给出（认 `XDG_CONFIG_HOME`，拼 `huixin/phrases.tsv`）；
  自检第 30-39 项 `:2615-2831` 已覆盖 export 头行、import 合并/坏行/缺头行等。
- `tools/settings.cpp:855-871` `writeJsonString(std::string_view, std::ostream &out)`
  （`\"`、`\\` 转义，`<0x20` 转 `\u00XX`，UTF-8 原样）；`phrase list --json` 是单行、末尾一个
  `\n`、键序固定。本单照同一风格。
- `tools/settings.cpp:3506-3552` `usage()`：`:3516-3517` 两行
  `  phrase export <文件>` / `  phrase import <文件>`，`:3549` 已有
  `phrase list --json 输出单行 JSON，含 entries、rows（key、text）；`。
- 退出码 `:39-42`：`kExitOk=0`、`kExitFail=1`、`kExitUsage=2`。
- 自检第 49 项 `:3426-3498`（`learn prune --json`），`:3500` `remove_all(home, ec)`，
  摘要打印在 `:3501-3503`；新断言加在第 49 项之后、`remove_all` 之前，作为第 50 项。
- 本机 `jq` 在 `/usr/bin/jq`。

## 要做

1. `tools/settings.cpp`：`phraseExport` 与 `phraseImport` 各增末尾参数 `bool json = false`
   （默认值，旧调用不变）。
2. `runPhrase` 的 `export` / `import` 分支支持 `--json`：
   - `--json` 置位（布尔、无值、可重复、可出现在命令前或文件参数前/后任意位置，不消耗下一参数）；
   - 恰好一个位置参数（文件名），多一个、少一个或未知 `--xxx` 参数都打 usage 退 2
     （未知 `--xxx` 先打 `未知参数: <arg>`，与 `list` 分支一致）；
   - `add` / `del` 与其它子命令行为不变；`export` / `import` 不带 `--json` 时用法不变。
3. 带 `--json` 时 stdout 打**单行** JSON（末尾一个 `\n`，不缩进），键序固定：
   - `phrase export`：`{"entries":N,"file":"…"}`，`file` 与文本模式同一绝对路径，走
     `writeJsonString`；
   - `phrase import`：`{"added":N,"skipped":N,"bad":N}`。
4. 错误路径不变：所有失败场景（读失败、写不进、改名失败、文件不存在、头行不对、用法错误）
   的 stderr 原行与退出码（1 / 2）与文本模式相同，stdout 为空；`--json` 不改变磁盘副作用
   （`import` 仍是 `added > 0` 才写盘；`export` 仍写 `<文件>.tmp` 再 rename）。
5. 不带 `--json` 时文本输出一字节不变。
6. `usage()`：`:3516` 改 `  phrase export <文件> [--json]`，`:3517` 改
   `  phrase import <文件> [--json]`；说明区在 `:3549` 后加两行：
   `phrase export --json 输出单行 JSON，含 entries 与 file；`、
   `phrase import --json 输出单行 JSON，含 added、skipped、bad；`。
7. 自检加第 50 项：复用第 30-39 项的短语夹具，断言 `phraseExport(..., true)` 单行 JSON 以
   `{"entries":2,"file":"` 开头、含导出文件的绝对路径、以 `"}\n` 结尾，文本模式仍为
   `entries=2 file=<同一路径>\n`；断言 `phraseImport(..., true)` 对含 1 条新行 + 1 条重复行 +
   1 条坏行的导出文件输出 `{"added":1,"skipped":1,"bad":1}\n` 且文本模式不变；断言头行不对时
   仍退 2、stdout 为空、短语表字节不变。
8. 只改 `tools/settings.cpp` 与 `docs/verification/b165.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `phraseExport` / `phraseImport` 文本输出任何字节；不改导入去重、坏行、写盘与退出码语义；
  不影响 `phrase list` / `add` / `del`。
- 不为了测试写 `~/.config/huixin`、`~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；
  夹具与输出只落 `build/` 下（跑 CLI 用 `XDG_CONFIG_HOME=build/<夹具>`，短语表是
  `<XDG_CONFIG_HOME>/huixin/phrases.tsv`）；不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （命令用 `$HOME` 或 `build/` 相对路径，输出里家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」）。

## 交付物

- `tools/settings.cpp` 的改动。
- `docs/verification/b165.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-settings build/huixin-settings-before`），贴
    `XDG_CONFIG_HOME=build/b165-cfg ./build/huixin-settings-before phrase export build/b165-out.txt --json`
    与 `phrase --json export …` 的 usage、`rc=2`；
  - 夹具造法（`build/b165-cfg/huixin/phrases.tsv` 两行）与 export / import 改前文本输出原样；
  - 改后文本输出与改前逐字节相同（`cmp` 结论），改后 export / import 的 `--json` 原始单行、
    `jq -e .` 解析通过，字段与文本逐项对照；两模式 `rc=0`；
  - `--json` 在命令前（`phrase --json export …`）、`--json` 在文件后各一条；重复 `--json` 一条；
    `phrase export --bad build/b165-out.txt` 一条（stderr 原行 + `rc=2`）；多给一个位置参数一条（`rc=2`）；
  - 错误路径原样：export 父目录不存在 `rc=1`、import 文件不存在 `rc=1`、import 头行不对 `rc=2`
    且短语表 `sha256sum` 不变（`--json` 与文本各一条对照，stdout 为空）；
    import 成功前后短语表内容与 `added/skipped/bad` 对照；
  - `usage()` 的 `phrase export` / `phrase import` 行与两条新说明行；
  - `./build/huixin-settings --selftest` 末尾 `total=… pass=… fail=0` 行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b165.md` 骨架，第 8 次 Bash 之前改过
`tools/settings.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b165.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
