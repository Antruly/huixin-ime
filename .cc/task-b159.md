# 任务：huixin-dict add / remove / export / import 加 `--json`（task-b159，Closes #848）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-dict list --json` 已在 b155 落地（单行、`writeJsonString` 转义），但 `add` / `remove` /
`export` / `import` 一给 `--json` 就打整份 usage 退 2（`tools/dict.cpp:524-530` 的显式拒绝），
脚本读结果还得按 `=` 与空格切。本单把 `--json` 扩到这四个子命令，与 `list --json` 同风格；
只改 `tools/dict.cpp` 与 `docs/verification/b159.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 3d8e4be`（`VERSION=0.3.39`）上复现。

- `tools/dict.cpp:449` `int main(int argc, char **argv)`；`:468-500` 预扫描只摘 `--path` /
  `--path=` / `--data-dir` / `--data-dir=`，其余进 `args`，所以 `--json` 现在留在 `args` 里。
- `tools/dict.cpp:524-530`：
  `if (command == "add" || command == "remove" || command == "export" || command == "import")`
  里 `std::find(args.begin(), args.end(), "--json")` 命中就 `usage(std::cerr); return kExitUsage;`。
- `tools/dict.cpp:511-523` `list` 分支：`args.size() == 1 && args[0] == "--json"` 才走
  `dictListJson`，否则带任意多余参数报 usage 退 2。
- `tools/dict.cpp:193-209` 已有 `writeJsonString(std::string_view, std::ostream &)`（`"`、`\` 转义，
  `<0x20` 转 `\u00XX`，UTF-8 原样）；`:211-246` `dictListJson` 是单行风格的样板（末尾一个 `\n`）。
- 输出点（文本）：
  - `dictAdd` `:125`，重复时 `:151` `out << "added=0\n"`，新增时 `:161` `out << "added=1\n"`；
    词或拼音不合法 `:134-136` 打 stderr 退 1。
  - `dictRemove` `:248`，`:287` `out << "removed=" << removed << '\n'`；没匹配 `:279-283` 打
    stderr 退 4；词库不存在 `:258-261` 退 4。
  - `dictExport` `:291`，`:345-346` `out << "entries=" << rows.size() << " file=" << <绝对路径> << '\n'`。
  - `dictImport` `:350`，`:442-443` `out << "added=" << added << " skipped=" << skipped << " bad=" << bad << '\n'`；
    文件不存在 `:354-356` 退 1；头行不对 `:375-377` 退 2。
- `tools/dict.cpp:28-39` `usage()`：四个子命令行与 `--json` 说明行。
- 现状实测（会红）：夹具 `build/b159-root/userdict.txt`，`./build/huixin-dict add --path build/b159-root/userdict.txt --json 测试 ci`
  打整份 usage，`rc=2`。
- 文本基线（同一夹具，调用顺序 add 新增 / add 重复 / export / import / remove 命中 / remove 未命中）：
  `added=1`、`added=0`、`entries=1 file=<绝对路径>`、`added=0 skipped=1 bad=0`、`removed=1`、
  stderr `没有匹配的词: 测试\tci` 且 `rc=4`。
- 本机 `jq` 在 `/usr/bin/jq`。

## 要做

1. `tools/dict.cpp`：把 `--json` 识别提到与 `--path` / `--data-dir` 同一段预扫描（布尔 `json`，
   不消耗下一个参数，任意顺序混用）；删掉 `:524-530` 的拒绝分支；`list` 分支改用该布尔
   （仍只允许 `--json` 作为唯一附加参数，多余参数照旧 usage 退 2）。
2. 四个子命令各增 JSON 输出（单行、末尾一个 `\n`、键序固定，字符串用 `writeJsonString`）：
   - `add --json`：`{"added":0}` / `{"added":1}`，退出码与文本一致。
   - `remove --json`：`{"removed":N}`；未命中 / 词库不存在仍走 stderr 退 4，stdout 不打 JSON。
   - `export --json`：`{"entries":N,"file":"<与文本 file= 同值>"}`。
   - `import --json`：`{"added":N,"skipped":N,"bad":N}`；头行错退 2、文件不存在退 1，stdout 不打 JSON。
3. 错误路径（stderr 文本与退出码）逐条不变；不带 `--json` 时五个子命令文本输出一字节不变。
4. `usage()`：`add [--json]`、`remove [--json]`、`export [--json]`、`import [--json]`，选项说明
   改成 `--json  单行 JSON 输出（各子命令）` 一类的通用说法。
5. 只改 `tools/dict.cpp` 与 `docs/verification/b159.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `list --json` 的输出格式与文本模式任何字节；不改退出码语义。
- 不为了测试写 `~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；夹具与输出只落 `build/` 下；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」，或只用 `build/` 相对路径）。

## 交付物

- `tools/dict.cpp` 的改动。
- `docs/verification/b159.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-dict build/huixin-dict-before`），贴四个子命令带 `--json`
    各一条的 usage 与 `rc=2`（可各截前 3 行 + 省略号）；
  - 夹具内容（含带 `"` 与 `\` 的条目、坏行），文本模式改前/改后各一份原始行 + `cmp` 逐字节一致的结论；
  - 四个子命令 `--json` 的原始行，`jq .` 解析通过，整数与对应文本输出逐项对照；
    `export --json` 的 `file` 与文本 `file=` 相等；`import --json` 覆盖 added/skipped/bad 都非零的夹具；
  - `remove --json` 删不到：stdout 为空 + stderr 原行 + `rc=4`；`import --json` 坏头行：`rc=2`；
  - `--json` 与 `--data-dir` 两种顺序各一条；
  - `usage()` 里四个子命令行与新说明行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b159.md` 骨架，第 8 次 Bash 之前改过
`tools/dict.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b159.md` 骨架**（节标题 + 口径写满），再动 `tools/dict.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
