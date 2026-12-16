# 任务：huixin-settings learn export/import/reset 加 `--json`（task-b166，Closes #869）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`learn list / stats / history / doctor / explain / prune` 与 `phrase export / import` 都能打单行 JSON 了，
但 `learn export` 只打 `entries=N file=<绝对路径>`，`learn import` 只打 `added=N merged=N bad=N`，
`learn reset --yes` 只打 `removed=N`，脚本仍要按行切。本单给这三个子命令补 `--json`，
只改 `tools/settings.cpp` 与 `docs/verification/b166.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main f5fa080`（`VERSION=0.3.39`）上复现。

- `tools/settings.cpp:1187-1230` `int learnExport(const std::string &root, const std::string &file,
  std::ostream &out, std::ostream &err)`：`learner.enabled()` 不过打 `学习数据打不开: …` 退 1；
  `learner.dump()` + `countDataLines(body)` 得条数；写 `<file>.tmp` 再 rename（写失败/改名失败打
  `写不进:` / `改名失败:` 退 1，失败清理临时文件）；最后 `out << "entries=" << entries << " file="
  << <绝对路径> << '\n'`，返回 `kExitOk`。
- `tools/settings.cpp:1233-1276` `int learnImport(const std::string &root, const std::string &file,
  std::ostream &out, std::ostream &err)`：文件不存在 `文件不存在: …` 退 1；读不了 `读不了: …` 退 1；
  跳过可选的 UTF-8 BOM 与行尾 `\r` 后比对头行 `kWeightsHeader`（`:864` = `# huixin-weights v1`），
  不对打 `头行不是 …` 退 `kExitUsage`（2）且不动盘；`learner.load(body)` 后
  `out << "added=" << stats.added << " merged=" << stats.merged << " bad=" << stats.bad << '\n'`，
  返回 `kExitOk`。
- `tools/settings.cpp:1279-1296` `int learnReset(const std::string &root, bool confirmed,
  std::ostream &out, std::ostream &err)`：`learner.enabled()` 不过退 1；`!confirmed` 打
  **stderr** `要删 <N> 条学习数据，加 --yes 才执行` 退 `kExitUsage`（2）；`confirmed` 时
  `out << "removed=" << learner.clear() << '\n'`，返回 `kExitOk`。
- `tools/settings.cpp:1618-1664` `runLearn`：先从 `argv[2..]` 摘掉 `--data-dir <目录>` /
  `--data-dir=<目录>`（非法值 usage 退 2），其余参数原样保留并重建 `argv`；`:1664` `command = argv[2]`。
- 三个分支现状（`origin/main` 实测，会红）：
  - `:1784-1790` `if (command == "export")`：`argc != 4` 直接 `usage(std::cerr)` 退 2，
    不认识 `--json`；实测 `./build/huixin-settings learn --data-dir build/b166-root export
    build/b166-out.txt --json` 打 usage、`rc=2`。
  - `:1791-1797` `if (command == "import")`：同样 `argc != 4` → usage 退 2。
  - `:1915-1927` `if (command == "reset")`：只认 `--yes`，其它参数打 `未知参数: <arg>` + usage 退 2；
    实测 `./build/huixin-settings learn --data-dir build/b166-root reset --json` 打
    `未知参数: --json` + usage、`rc=2`；`reset` 不带 `--yes` 打 `要删 N 条学习数据，加 --yes 才执行`、`rc=2`。
- `tools/settings.cpp:855-871` `writeJsonString(std::string_view, std::ostream &out)`（`\"`、`\\`
  转义，`<0x20` 转 `\u00XX`，UTF-8 原样）；现有 `--json` 都是单行、末尾一个 `\n`、键序固定。
  本单照同一风格。
- `tools/settings.cpp:3618-3621` `usage()` 三行 `  learn export <文件>` / `  learn import <文件>` /
  `  learn reset [--yes]`；`:3640-3643` 已有 prune/drop/undo/import/reset 的说明行（`:3643` 是
  `learn import 按 (pattern, target) 合并导入，learn reset 清空。`）。
- 退出码 `:39-42`：`kExitOk=0`、`kExitFail=1`、`kExitUsage=2`。
- 自检第 50 项是 `:3513-3593`（phrase export/import --json），`:3595` `remove_all(home, ec)`，
  摘要打印在 `:3596-3598`；新断言加在第 50 项之后、`remove_all` 之前，作为第 51 项。
  当前 `./build/huixin-settings --selftest | tail -1` 是 `total=51 pass=51 fail=0`（加一项后应为 52）。
- 本机 `jq` 在 `/usr/bin/jq`。

## 要做

1. `tools/settings.cpp`：`learnExport`、`learnImport`、`learnReset` 各增末尾参数 `bool json = false`
   （默认值，旧调用不变）。
2. `runLearn` 的 `export` / `import` 分支支持 `--json`：
   - `--json` 置位（布尔、无值、可重复、可出现在子命令词之后的任意位置——文件参数前或后，不消耗下一参数）；
   - 恰好一个位置参数（文件名），多一个、少一个或未知 `--xxx` 参数都打 usage 退 2
     （未知 `--xxx` 先打 `未知参数: <arg>`，与 `reset` / `explain` 分支一致）；
   - 不要求也不改 `learn --json export …`（`--json` 必须出现在子命令词之后，与 list/stats/doctor 等一致；
     该写法现状 usage 退 2 保持不变）。
3. `runLearn` 的 `reset` 分支支持 `--json`：`--yes` 与 `--json` 可任意顺序、各自可重复；
   未知参数仍打 `未知参数: <arg>` + usage 退 2；`--json` 不能替代 `--yes`。
4. 带 `--json` 时 stdout 打**单行** JSON（末尾一个 `\n`，不缩进），键序固定：
   - `learn export`：`{"entries":N,"file":"…"}`，`file` 与文本模式同一绝对路径，走 `writeJsonString`；
   - `learn import`：`{"added":N,"merged":N,"bad":N}`；
   - `learn reset --yes`：`{"removed":N}`。
5. 错误路径不变：所有失败场景（学习数据打不开、写不进、改名失败、文件不存在、读不了、头行不对、
   用法错误、reset 缺 `--yes`）的 stderr 原行 / stdout / 退出码（1 / 2）与文本模式相同，
   `--json` 时 stdout 仍为空；`--json` 不改变磁盘副作用（export 仍写 `<文件>.tmp` 再 rename；
   import 合并语义与 reset 清空语义不变）。
6. 不带 `--json` 时文本输出一字节不变。
7. `usage()`：`:3619` 改 `  learn export <文件> [--json]`，`:3620` 改 `  learn import <文件> [--json]`，
   `:3621` 改 `  learn reset [--yes] [--json]`；说明区在 `:3643` 后加三行：
   `learn export --json 输出单行 JSON，含 entries 与 file；`、
   `learn import --json 输出单行 JSON，含 added、merged、bad；`、
   `learn reset --json 输出单行 JSON，含 removed；`。
8. 自检加第 51 项：复用第 20 项附近的 `learn` 夹具（`build` 下临时 `home`），断言：
   - `learnExport(..., true)` 单行 JSON 以 `{"entries":` 开头、含导出文件绝对路径、以 `"}\n` 结尾，
     条数与文本模式的 `entries=N` 一致；文本模式原样；
   - `learnImport(..., true)` 对含新行/重复行/坏行的导出文件输出 `{"added":…,"merged":…,"bad":…}\n`，
     三个计数与同一输入下文本模式一致；
   - `learnReset(..., false, ..., true)` 仍退 2、stdout 为空、stderr 原句不变；
     `learnReset(..., true, ..., true)` 输出 `{"removed":N}\n` 且 N 与文本模式一致，清空后学习表条数为 0；
   - 头行不对时 `learnImport(..., true)` 仍退 2、stdout 为空、学习表字节不变。
9. 只改 `tools/settings.cpp` 与 `docs/verification/b166.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改三个函数的文本输出任何字节；不改导入合并、头行校验、reset 清空与退出码语义；
  不影响 `learn list / stats / history / drop / undo / doctor / explain / prune`。
- 不为了测试写 `~/.local/share/huixin`、`~/.local/share/qingjian`、`~/.config/fcitx5/` 或真实数据；
  夹具与输出只落 `build/` 下（跑 CLI 用 `learn --data-dir build/<夹具>`，或
  `XDG_DATA_HOME=build/<夹具>` 且数据在 `<夹具>/huixin/learning/`）；不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （命令用 `$HOME` 或 `build/` 相对路径，输出里家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」）。

## 交付物

- `tools/settings.cpp` 的改动。
- `docs/verification/b166.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-settings build/huixin-settings-before`），贴
    `learn --data-dir <夹具> export <文件> --json` 的 usage、`rc=2`，与 `learn --data-dir <夹具> reset --json`
    的 `未知参数: --json` + usage、`rc=2`；
  - 夹具造法（学习表 `learning/weights.tsv` 至少 2–3 行，含一条重复/坏行用于 import），
    贴改前 export / import / reset --yes 的文本输出原样；
  - 改后文本输出与改前逐字节相同（`cmp` 结论），改后三个 `--json` 的原始单行、`jq -e .` 解析通过，
    字段与文本逐项对照；两模式 `rc=0`；
  - `--json` 在文件前（`learn export --json <文件>`）与文件后各一条；重复 `--json` 一条；
    `learn reset --json`（缺 `--yes`）一条（stderr 原句 + `rc=2`）；`learn reset --yes --json` 一条；
    `learn export --bad <文件>` 一条（`未知参数: --bad` + `rc=2`）；多给一个位置参数一条（`rc=2`）；
  - 错误路径原样：export 父目录不存在 `rc=1`、import 文件不存在 `rc=1`、import 头行不对 `rc=2`
    且学习表 `sha256sum` 不变（`--json` 与文本各一条对照，stdout 为空）；
  - `usage()` 的三个 `learn export/import/reset` 行与三条新说明行；
  - `./build/huixin-settings --selftest` 末尾 `total=… pass=… fail=0` 行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b166.md` 骨架，第 8 次 Bash 之前改过
`tools/settings.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b166.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
