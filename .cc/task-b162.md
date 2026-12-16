# 任务：huixin-settings phrase list 加 `--json`（task-b162，Closes #857）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`learn list` / `learn stats` / `learn history` / `learn explain` 都能 `--json`，
但 `huixin-settings phrase list` 仍只打 `缩写\t内容` 两个制表符列，脚本要按列切。
本单给 `phrase list` 补 `--json`，只改 `tools/settings.cpp` 与 `docs/verification/b162.md`，
不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main dac2795`（`VERSION=0.3.39`）上复现。

- `tools/settings.cpp:395-410` `int phraseList(const std::string &path, std::ostream &out,
  std::ostream &err)`：`readPhraseDocument` 失败打 `reason` 退 1；否则逐行
  `parsePhraseLine(line, key, text)`，能解析的打 `key\ttext\n`，坏行静默跳过；文件不存在
  `readPhraseDocument` 返回 true 且 `doc.lines` 为空（`:299-306`），所以空/缺表退 0 且无输出。
  函数内不写盘。别处调用：自检 `:1989`、`:1995`。加 `bool json = false` 默认值即可保持旧调用不变。
- `tools/settings.cpp:3181-3215` `runPhrase(argc, argv)`：`list` 分支 `:3193-3199` 只认
  `argc == 3`，否则 usage 退 2，没有任何选项解析。现状实测（会红）：
  - `XDG_CONFIG_HOME=<夹具> ./build/huixin-settings phrase list --json`
    打整份 usage 到 stderr、`rc=2`（把 `--json` 当多余参数）；
  - 同一夹具 `phrase list` 打 `waijian\t外检` / `youxiang\t"邮箱"\x` 两行、`rc=0`
    （第三行 `badline` 被跳过）；空配置目录 `phrase list` 无输出、`rc=0`。
- 短语表路径 `defaultPhrasesPath()`（`src/core/phrase_table.cpp:40-46`）=
  `platform::configDir() + "/phrases.txt"`，`configDir()`（`src/fcitx5/platform_posix.cpp:58-64`）
  = `<XDG_CONFIG_HOME 或 ~/.config>/huixin`，所以夹具放 `<临时根>/huixin/phrases.txt`。
- `tools/settings.cpp:829-846` `writeJsonString(std::string_view, std::ostream &out)`
  （`"`、`\` 转义，`<0x20` 转 `\u00XX`，UTF-8 原样）；`:857-886` `learnList` 的 `--json`
  是单行、末尾一个 `\n`、键序固定，本单照同一风格。
- `tools/settings.cpp:3136-3178` `usage()`：`:3143` 行 `  phrase list`；
  `:3163-3166` 已有四行 `learn … --json 输出单行 JSON，含 …；` 说明；
  `:3176-3177` 是 `phrase export …` 说明。
- 退出码 `:39-42`：`kExitOk=0`、`kExitFail=1`、`kExitUsage=2`。`--help` 走 `:3230` 附近打 usage 退 0。
- 自检 `selftest()` `:1841` 起，第 7 项 `:1980-2000` 是 `短语 add/list/del` 样板，
  第 46 项到 `:3128` 结束，摘要打印在 `:3130-3133`；新断言加在第 46 项之后、
  `remove_all(home, ec)` 之前，作为第 47 项。
- 本机 `jq` 在 `/usr/bin/jq`。

## 要做

1. `tools/settings.cpp`：`phraseList` 增 `bool json = false`（默认值，旧调用不变）。
   `runPhrase` 的 `list` 分支自己解析 `argv[3..]`：
   - `--json` 置位（布尔、无值、可重复、可出现在任意位置，不消耗下一个参数）；
   - 以 `--` 开头的其它参数打 `未知参数: <arg>` + usage，退 2；
   - 其余当多余位置参数走 usage，退 2（与现状一致）。
2. 带 `--json` 时 stdout 打**单行** JSON（末尾一个 `\n`，不缩进），键序固定：
   `{"entries":N,"rows":[{"key":"…","text":"…"}]}`
   - `rows` 顺序与文本行一致（`doc.lines` 原序），坏行同样跳过、不进 `rows`；
   - `entries` 是 `rows` 的条数（不是 `doc.lines` 的行数）；
   - `key` / `text` 走 `writeJsonString`；空表/缺表打 `{"entries":0,"rows":[]}\n`，退 0；
   - 读失败（`readPhraseDocument` 返回 false）的 stderr 与退出码 1 与文本模式相同，stdout 为空。
   - 仍然只读：不写盘，`phrases.txt` 字节不变。
3. 不带 `--json` 时文本输出一字节不变；`phrase add/del/export/import` 参数与输出不变。
4. `usage()`：`:3143` 改 `  phrase list [--json]`，说明区加一行
   `phrase list --json 输出单行 JSON，含 entries、rows（key、text）；`。
5. 自检加第 47 项：直接调 `phraseList(path, out, err, true)`（或经 `runPhrase`），
   夹具含两条合法行（其中一条 `text` 带 `"` 与 `\`）加一行坏行，断言 JSON 逐字节等于期望、
   `entries=2`、坏行不出现、文本模式不变、调用前后文件字节相同。
6. 只改 `tools/settings.cpp` 与 `docs/verification/b162.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `phraseList` 文本输出任何字节；不改退出码语义；不给 `phrase add/del/export/import` 加选项。
- 不为了测试写 `~/.config/huixin`、`~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；
  夹具与输出只落 `build/` 下（跑 CLI 用 `XDG_CONFIG_HOME=build/<夹具>`）；不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （命令用 `$HOME` 或 `build/` 相对路径，输出里家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」）。

## 交付物

- `tools/settings.cpp` 的改动。
- `docs/verification/b162.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-settings build/huixin-settings-before`），贴
    `XDG_CONFIG_HOME=build/b162-root ./build/huixin-settings-before phrase list --json`
    的 usage 原行与 `rc=2`；
  - 夹具造法（`build/b162-root/huixin/phrases.txt`，两条合法行的一条 `text` 带 `"` 与 `\`，
    第三行 `badline`），改前/改后文本模式各一份原始输出 + `cmp` 结论，两模式 `rc=0`；
    命令前后 `sha256sum` 相等；
  - `--json` 原始单行、`jq -e .` 解析通过，`entries` / `rows` 的 `key` / `text` 与文本行逐项对照；
  - 空表（删掉 phrases.txt）`--json` 与文本各一条（`{"entries":0,"rows":[]}`，`rc=0`）；
  - `--json` 在 `list` 前、后各一条；重复 `--json` 一条；`phrase list a` 与
    `phrase list --bad` 各一条（stderr 原行 + `rc=2`）；
  - `usage()` 的 `phrase list` 行与新说明行；
  - `./build/huixin-settings --selftest` 末尾 `total=… pass=… fail=0` 行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b162.md` 骨架，第 8 次 Bash 之前改过
`tools/settings.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b162.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
