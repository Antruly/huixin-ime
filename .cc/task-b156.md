# 任务：huixin-import 加 `--json`（task-b156，Closes #839）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-learn-report`（b143）、`huixin-doctor`（b145）、`huixin-dict list`（b155）都有 `--json` 单行输出，
`huixin-import` 仍只打「key=value」文本行，脚本要自己按空格切。本单给 `huixin-import` 补 `--json`，
只动 `tools/import.cpp` 与 `docs/verification/b156.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 8ae8cfa`（`VERSION=0.3.39`）上复现。

- `tools/import.cpp:1-6` 文件头注释列出 `--from` / `--to` / `--data-dir` / `--replace` 四项，无 `--json`。
- `tools/import.cpp:15-20` `struct Options` 四个字段：`from`、`to`、`dataDir`、`replace`（`bool`，`false`）。
- `tools/import.cpp:22-25` `printUsage()`：
  `用法: huixin-import --from <dir> [--to <root>] [--data-dir <dir>] [--replace]` +
  `  --data-dir <dir> 与 --to 同义，--to 优先`。
- `tools/import.cpp:31-75` 参数循环：`:65` `else if (arg == "--replace")`，`:67` `--help|-h` 打 usage 退 0，
  `:70-74` 未知参数打 `未知参数: <arg>` + `printUsage()` 退 2。
- `tools/import.cpp:76-79` 缺 `--from` 打 usage 退 2；`:80-89` 优先级 `--to` > `--data-dir` > `defaultDataHome()`。
- `tools/import.cpp:97-100` `runImport()` 失败 stderr 打 `error` 退 2；`:102-106` 文本行
  `weights= weights_skipped= bad_lines= ngram= ngram_bad_lines=`；`:107-109` 未覆盖且 `words > 0` 时
  stderr 打 `已有产物未覆盖；加 --replace 重写`；`:110` 恒退 0。
- 现状实测（会红）：`./build/huixin-import --from tests/import/tiny --to <临时目录> --json`
  打 `未知参数: --json` + 两行 usage，`rc=2`。
- 文本模式基线（`tests/import/tiny`）：首次 `weights=3 weights_skipped=0 bad_lines=0 ngram=2 ngram_bad_lines=0`
  `rc=0`；同一目标目录再跑一次 `weights=0 weights_skipped=3 bad_lines=0 ngram=0 ngram_bad_lines=0`
  `rc=0` + stderr `已有产物未覆盖；加 --replace 重写`。
- 夹具 `tests/import/tiny/user-choices.tsv`：注释行 + `nihao\t你好\t12` / `shijie\t世界\t7` / `waijian\t外检\t4`；
  `user-ngram.tsv`：注释行 + `你好\t世界\t9` / `世界\t和平\t5`。
- 全仓库没有探针/测试断言 `huixin-import` 的 usage 文本；`scripts/measure.sh:189-190` 只跑
  `./build/huixin-import --from ... --to ...`（不带 `--json`）。
- 本机 `jq` 在 `/usr/bin/jq`，验收可用它校验 JSON 合法性。

## 要做

1. `tools/import.cpp` 的 `Options` 增加 `bool json = false;`，参数循环认 `--json`（任意位置可给，无值）：
   - `--json` 与 `--from` / `--to` / `--data-dir` / `--replace` 任意顺序混用；
   - `--json` 不带值，不消耗下一个参数；未知参数路径与退出码不变。
2. 成功路径（`runImport()` 返回 true）分两种输出：
   - 不带 `--json`：`:102-106` 文本行一字节不变（字段顺序、空格、尾随换行原样）；
   - 带 `--json`：打**单行** JSON（末尾一个 `\n`，不缩进）：
     `{"weights":N,"weights_skipped":M,"bad_lines":K,"ngram":X,"ngram_bad_lines":Y}`
     键序固定；数字口径与文本行逐项一致：
     `weights = wroteWeights ? words : 0`、`weights_skipped = wroteWeights ? 0 : words`、
     `bad_lines = badLines`、`ngram = wroteNgram ? ngram : 0`、`ngram_bad_lines = ngramBadLines`。
3. 失败路径不变：`runImport()` 失败 stderr 打 `error` 退 2（不打 JSON）；缺 `--from`、`--json` 以外未知参数
   仍打 usage 退 2；未覆盖时的 `已有产物未覆盖；加 --replace 重写` 仍在 stderr（两种模式都打）。
4. `printUsage()` 用法行末尾补 `[--json]`，并在 `--data-dir` 说明行下补一行
   `  --json           汇总打成单行 JSON；不带则输出文本行`。文件头注释补 `--json` 一行。
5. 只改 `tools/import.cpp` 与 `docs/verification/b156.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、`tools/import_core.*`、其它 `tools/*`。
- 不改 `import_core` 的行为与产物内容（`weights.tsv` / `ngram.tsv` 字节不变）。
- 不为了测试写 `~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；夹具与输出只落 `build/` 下；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」，或只用 `build/` 相对路径）。

## 交付物

- `tools/import.cpp` 的改动。
- `docs/verification/b156.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-import build/huixin-import-before`），贴
    `build/huixin-import-before --from tests/import/tiny --to build/b156-root-before --json` 的
    `未知参数: --json`、两行 usage 与 `rc=2`；
  - 文本模式改前/改后各一份原始行，给 `cmp` 逐字节一致的结论（改后不带 `--json`）；
  - `--json` 单行原始输出 + `jq .` 解析通过，逐项对 `weights` / `weights_skipped` / `bad_lines` /
    `ngram` / `ngram_bad_lines` 与同夹具文本行一致；
  - 空夹具（`build/b156-empty` 下无有效行）的文本行与 JSON 各一份（五个字段都是 0）；
  - 第二次不覆盖场景：同一目标跑两遍，文本与 `--json` 的 `weights=0` / `weights_skipped=3` 对应值，
    以及 stderr 的 `已有产物未覆盖；加 --replace 重写`；
  - `--json` 与 `--replace`、`--data-dir` 混用各一条原始输出；
  - `--from` 指向不存在目录的 `rc=2` 与 stderr 首行；
  - `./build/huixin-import --help` 的用法行与 `--json` 说明行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh build/huixin-ime_*.deb`
    的末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b156.md` 骨架，第 8 次 Bash 之前改过
`tools/import.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b156.md` 骨架**（节标题 + 口径写满），再动 `tools/import.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
