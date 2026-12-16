# 任务：huixin-settings learn drop/undo 加 `--json`（task-b167，Closes #872）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`learn list / stats / history / doctor / explain / prune / export / import / reset` 都能打单行 JSON 了，
但两个会改盘的子命令 `learn drop` 与 `learn undo` 仍只有 `removed=N` / `found=…` 的文本行，脚本只能按 `\t` 切。
本单给这两个子命令补 `--json`，只改 `tools/settings.cpp` 与 `docs/verification/b167.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main f02fdff`（`VERSION=0.3.39`）上复现。

- `tools/settings.cpp:1076-1091` `int learnDrop(const std::string &root, const std::string &pattern,
  const std::string &target, std::ostream &out, std::ostream &err)`：`learner.enabled()` 不过打
  **stderr** `学习数据打不开: <root>` 退 1；否则 `learner.undo(pattern, target)`，
  `out << "removed=" << (removed ? 1 : 0) << '\n'`，返回 `removed ? 0 : 4`。
- `tools/settings.cpp:1093-1115` `int learnUndo(const std::string &root, std::ostream &out,
  std::ostream &err)`：同样 enabled 检查；`learner.undoLast()` 的 `result.found` 为假时
  `out << "found=0\n"` 退 4；成功时 `learner.flush()`，`snprintf` `%.4f` 权重，输出
  `found=1\tpattern=<p>\ttarget=<t>\tremoved=<0/1>\tw=<w>\n`，退 0。
- `tools/settings.cpp:1749-1761` `runLearn` 的 `drop` 分支：`argc != 5` 直接 `usage(std::cerr)` 退 2
  （`argv[3]`/`argv[4]` 是缩写与词）；`undo` 分支：`argc != 3` 直接 usage 退 2。
- 现状实测（`build/huixin-settings`，夹具 `build/b167-fix/learning/weights.tsv` 一行
  `jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t2026-01-01T00:00:00\tselect\t1`）：
  - `./build/huixin-settings learn --data-dir build/b167-fix drop jian 见 --json` 打 usage、`rc=2`；
  - `./build/huixin-settings learn --data-dir build/b167-fix undo --json` 打 usage、`rc=2`；
  - 文本模式 `drop jian 见` 打 `removed=1`、`rc=0`；随后 `undo` 打
    `found=1\tpattern=jian\ttarget=见\tremoved=0\tw=0.0800`、`rc=0`。
- `tools/settings.cpp:1618-1664` `runLearn` 先摘掉任意位置的 `--data-dir <目录>` / `--data-dir=<目录>`
  再重建 argv，所以本单只需处理子命令词之后的参数。
- 退出码 `:39-42`：`kExitOk=0`、`kExitFail=1`、`kExitUsage=2`、`kExitNotFound=4`。
- `tools/settings.cpp:868-884` `writeJsonString`（`"`/`\` 转义、`<0x20` 转 `\u00xx`、UTF-8 原样）；
  现有 `--json` 都是单行、末尾一个 `\n`、键序固定（见 `:3774-3776` 的说明与 `:3719` 第 51 项断言）。
- `tools/settings.cpp` 的 `usage()`：`:3746` `  learn drop <缩写> <词>（删不到时退出码 4）`、
  `:3747` `  learn undo（回滚最近一条学习，栈空退出码 4）`；说明区 `:3771-3776`；
  `learn drop --json` / `learn undo --json` 尚未出现在说明区。
- 自检最后一项是 `:3625-3722` 的第 51 项（`learn export/import/reset --json`）；当前
  `./build/huixin-settings --selftest | tail -1` 是 `total=52 pass=52 fail=0`（加一项后应为 53）。
- 本机 `jq` 在 `/usr/bin/jq`。

## 要做

1. `learnDrop`、`learnUndo` 各增末尾参数 `bool json = false`（默认值，旧调用不变）。
2. `runLearn` 的 `drop` 分支支持 `--json`：`--json` 置位（布尔、无值、可重复、可出现在子命令词之后的
   任意位置——两个位置参数前/中/后均可，不消耗下一个参数）；恰好两个位置参数，多一个、少一个打 usage 退 2；
   未知 `--xxx` 先打 stderr `未知参数: <arg>` 再 usage 退 2（与 export/import/reset 一致）。
   不要求也不改 `learn --json drop …`（仍是 usage 退 2）。
3. `runLearn` 的 `undo` 分支支持 `--json`：`--json` 可重复；除 `--json` 外出现任何参数：
   `--xxx` 先打 `未知参数: <arg>` + usage 退 2，其余打 usage 退 2；`learn --json undo` 不变，仍 usage 退 2。
4. 带 `--json` 时 stdout 打**单行** JSON（末尾一个 `\n`、不缩进、键序固定；字符串走 `writeJsonString`）：
   - `learn drop`：`{"pattern":"…","target":"…","removed":N}`，`removed` 为 1 或 0，与文本模式一致；
   - `learn undo` 栈空：`{"found":0}`；
   - `learn undo` 成功：`{"found":1,"pattern":"…","target":"…","removed":N,"w":0.0800}`，`w` 与文本模式同
     `%.4f` 字面。
5. 退出码与错误路径不变：`drop` 删到、`undo` 成功退 0；`drop` 删不到、`undo` 栈空退 4；学习数据打不开时
   stderr `学习数据打不开: <root>`、stdout 为空、退 1（`--json` 也一样）；用法错误退 2、stdout 为空。
   `--json` 不改变磁盘副作用（drop 仍立即写盘，undo 仍 flush 撤销一条）。
6. 不带 `--json` 时文本输出一字节不变。
7. `usage()`：`:3746` 改 `  learn drop <缩写> <词> [--json]（删不到时退出码 4）`，
   `:3747` 改 `  learn undo [--json]（回滚最近一条学习，栈空退出码 4）`；说明区在 `:3776` 后加两行：
   `learn drop --json 输出单行 JSON，含 pattern、target、removed；`、
   `learn undo --json 输出单行 JSON，含 found，成功时附 pattern、target、removed、w；`。
8. 自检加第 52 项（第 51 项之后、`remove_all` 之前），用 `build` 下临时 `home` 的独立夹具目录（例如
   `home + "/learn-drop-undo-json"`，别复用第 19/44 项的目录、不改旧断言），断言：
   - `learnDrop(..., true)` 命中时输出 `{"pattern":"…","target":"…","removed":1}\n` 且退 0，
     再删同一条输出 `"removed":0` 且退 4；文本模式 `removed=1\n` / `removed=0\n` 原样；
   - `learnDrop(..., true)` 对打不开的根（如不存在的目录）退 1、stdout 为空、stderr 原句；
   - `learnUndo(..., true)` 栈空输出 `{"found":0}\n` 退 4；撤销栈非空时输出
     `{"found":1,"pattern":"…","target":"…","removed":…,"w":…}\n` 退 0，字段与文本模式逐项一致；
   - `learnUndo(..., true)` 对打不开的根退 1、stdout 为空、stderr 原句。
9. 只改 `tools/settings.cpp` 与 `docs/verification/b167.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `learnDrop`/`learnUndo` 的文本输出任何字节；不改撤销栈、落盘与退出码语义；
  不影响 `learn list / stats / history / export / import / doctor / explain / prune / reset` 与 `phrase` 各子命令。
- 不为了测试写 `~/.local/share/huixin`、`~/.local/share/qingjian`、`~/.config/fcitx5/` 或真实数据；
  夹具与输出只落 `build/` 下（跑 CLI 用 `learn --data-dir build/<夹具>`，或
  `XDG_DATA_HOME=build/<夹具>` 且数据在 `<夹具>/huixin/learning/`）；不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （命令用 `$HOME` 或 `build/` 相对路径，输出里家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」）。

## 交付物

- `tools/settings.cpp` 的改动。
- `docs/verification/b167.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前留旧二进制（`cp build/huixin-settings build/huixin-settings-before`），贴
    `learn --data-dir <夹具> drop jian 见 --json` 与 `learn --data-dir <夹具> undo --json` 的 usage、`rc=2`；
  - 夹具造法（`build/b167-fixture/learning/weights.tsv` 至少 2–3 行合法条目），贴改前 `drop`、`undo`
    的文本原始输出（成功、删不到与栈空各一条，带 `rc`）；
  - 改后文本输出与改前逐字节相同（`cmp` 结论）；改后 `drop --json`、`undo --json`（成功与栈空）的原始单行、
    `jq -e .` 解析通过、字段与文本逐项对照；
  - `--json` 在位置参数前/中/后各一条、重复 `--json` 一条；`learn --json drop jian 见` 与
    `learn --json undo` 各一条（usage + `rc=2`）；
  - `learn drop jian 见 --bad` 一条（`未知参数: --bad` + `rc=2`）；`learn undo --bad` 一条；
    `drop` 少一个/多一个位置参数各一条（`rc=2`）；`undo extra` 一条（`rc=2`）；
  - 错误路径原样：学习数据打不开（`--json` 与文本各一条，stdout 为空、stderr 原句、`rc=1`）；
  - `usage()` 的两个 `learn drop/undo` 行与两条新说明行；
  - `./build/huixin-settings --selftest` 末尾 `total=53 pass=53 fail=0` 行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 末尾汇总行。
- `## 4. 结论` 一节逐条对上面的验收点写「是/否」并附行号；`## 5.` 写未覆盖项。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 6 次。第 3 次 Bash 之前写出 `docs/verification/b167.md` 骨架，第 8 次 Bash 之前改过
`tools/settings.cpp`。构建过了就先落文档再做 --deb。

**第 10 分钟前先建 `docs/verification/b167.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
