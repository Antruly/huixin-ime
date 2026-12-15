# 任务：huixin-dict list 加 `--json`（task-b155，Closes #836）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-learn-report`（b143）与 `huixin-doctor`（b145）都有 `--json` 机器可读输出，
`huixin-dict list` 还只打「词\t拼音」文本行，脚本要自己按制表符切并跳过末行 `total=`。
本单给 `list` 补 `--json`，与 `--path` / `--data-dir` 共存。只动 `tools/dict.cpp` 与
`docs/verification/b155.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main b5b701e`（`VERSION=0.3.39`）上 `./scripts/build.sh` 后复现。

- `tools/dict.cpp:28` `usage()`：第 31 行是 `"  list                       列全部条目，末尾 total=<n> bad=<m>\\n"`。
- `tools/dict.cpp:393` `main()`：第 404-433 行先把任意位置的 `--path` / `--path=` / `--data-dir` / `--data-dir=`
  摘掉，其余参数收进 `args`；第 455 行 `if (command == "list")` 要求 `args` 为空，否则 `usage()` 退 2，
  第 460 行调 `dictList(path, std::cout, std::cerr)`。
- `tools/dict.cpp:164` `dictList(path, out, err)`：逐行 `parseUserDictLine()`，`Entry` 打
  `word << '\t' << pinyin << '\n'` 并 `++total`，`Bad` 只 `++bad`，`Skip` 跳过；末尾打
  `total=<n> bad=<m>`，恒返 `kExitOk`。文件读不了时报 `reason` 返 `kExitFail`（1）。
- 现状实测（会红）：`./build/huixin-dict list --path build/b155-fixture/userdict.txt --json`
  打完整 `usage()`，`rc=2`（`--json` 被当成多余位置参数）。
- 夹具参考（`build/b155-fixture/userdict.txt`）：
  `# userdict` / `测试\tceshi` / `"q"\ta` / `badline` —— 文本 `list` 出两条 + `total=2 bad=1`。
- 本机 `jq` 在 `/usr/bin/jq`，验收可用它校验 JSON 合法性。

## 要做

1. `tools/dict.cpp` 的 `main()` 识别 `list` 子命令后的 `--json`（`list` 只认这一种新参数）：
   - `list --json` → 调 JSON 版本；`list` 不带 `--json` 走原 `dictList()`，行为逐字节不变；
   - `--json` 出现在 `add` / `remove` / `export` / `import` 后面时 `usage(std::cerr)` 并退 2；
   - `list --json` 仍可和 `--path` / `--data-dir` 任意顺序混用。
2. `list --json` 输出**单行** JSON（末尾一个 `\n`，不加缩进、不换行）：
   ```
   {"entries":[{"word":"…","pinyin":"…"},…],"total":N,"bad":M}
   ```
   - 键序固定，`entries` 按文件中出现顺序；
   - `total` 与 `bad` 口径必须与文本 `dictList()` 完全一致（`Bad` 计入 `bad`、`Skip` 不计、坏行不进 `entries`）；
   - 空词库：`{"entries":[],"total":0,"bad":0}`，退 0；文件读不了与文本模式同口径（stderr 报 `reason`，退 1）。
3. JSON 字符串转义：`"` → `\"`、`\` → `\\`，字节值 `< 0x20` → `\u00XX`（小写十六进制两位，如 `\u0009`）；
   UTF-8 非 ASCII 字节原样输出，不转义。
4. `usage()` 的 `list` 行改为 `list [--json]                  列全部条目，末尾 total=<n> bad=<m>`，
   另补一行 `--json                     配合 list：单行 JSON 输出`。
5. 只改 `tools/dict.cpp` 与 `docs/verification/b155.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `add` / `remove` / `export` / `import` 的行为与输出，不改文本 `list` 的任何字节。
- 不为了测试写 `~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；夹具只落 `build/` 下；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」，或只用 `build/` 相对路径）。

## 交付物

- `tools/dict.cpp` 的改动。
- `docs/verification/b155.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-dict build/huixin-dict-before`），贴
    `build/huixin-dict-before list --path build/b155-fixture/userdict.txt --json` 的完整 usage 与 `rc=2`；
  - 夹具内容与行数（含正常条目、带 `"` 与 `\` 的词、坏行、注释行）；
  - 同一夹具上 `list --path ...`（文本，改前/改后各一份，给 `cmp` 一致的结论）与
    `list --path ... --json` 原始单行，`jq .` 解析通过、`jq '.entries|length'` / `jq .total` / `jq .bad`
    与文本模式 `total=` / `bad=` 逐项对得上；
  - `list --data-dir build/b155-fixture --json`（与 `--path` 同一输出，`cmp` 或 diff 一致）；
  - 坏路径：文件不存在时 `list --json` 的 `rc=1` 与 stderr 行；
  - `add 测试 ceshi --json`（或其它子命令带 `--json`）退 2 的原始行；
  - `./build/huixin-dict --help` 里 `list [--json]` 与 `--json` 两行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh build/huixin-ime_*.deb` 的末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b155.md` 骨架，第 8 次 Bash 之前改过
`tools/dict.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b155.md` 骨架**（节标题 + 口径写满），再动 `tools/dict.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
