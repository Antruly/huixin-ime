# 任务：huixin-settings list/get/set 加 `--json`（task-b169，Closes #878）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`phrase *` 与 `learn *` 子命令都能打单行 JSON，但顶层 `list` / `get` / `set` 还没有 `--json`：三个命令带 `--json` 目前一律打 usage、退 2。脚本读配置当前值与默认值只能解析制表符文本。本单给这三个顶层命令补 `--json`，只改 `tools/settings.cpp` 与 `docs/verification/b169.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 7ec66af`（`VERSION=0.3.39`）上核对。

- `tools/settings.cpp:91-107` `int listConfig(const std::string &path, std::ostream &out)`：表头 `名称\t当前值\t默认值\t说明\n`，随后按 `huixin_cli::configKeys()` 顺序逐行 `key\tcurrent\tdefault\ttooltip\n`（`current` 读不出填 `?`），返回 `kExitOk`。
- `tools/settings.cpp:109-131` `int getConfig(const std::string &path, const std::string &name, std::ostream &out, std::ostream &err)`：
  `canonicalKey(name)` 为空 → `err << "未知配置项: " << name << '\n'` 退 `kExitFail`；`readKeyValue` 失败 → `err << "读不出配置项: " << key << '\n'` 退 `kExitFail`；成功 `out << value << '\n'` 退 `kExitOk`。
- `tools/settings.cpp:224-246` `int setConfig(const std::string &path, const std::string &name, const std::string &raw, std::ostream &err)`：
  成功时**不写 stdout**；未知键 / 坏值打 `err << reason << '\n'` 退 1；`saveConfig` 失败 → `err << "写不进配置: " << path << '\n'` 退 1。
- `tools/settings.cpp:4186-4213` `main` 顶层分派：`list` 要求 `argc == 2`（`:4187`），`get` 要求 `argc == 3`、`set` 要求 `argc == 4`（`:4199-4200`），否则 `usage(std::cerr)` 退 `kExitUsage`。`:4214` 是 `reload`。
- `tools/settings.cpp:4010-4065` `usage()`：`:4012` `  list`、`:4013` `  get <名称>`、`:4014` `  set <名称> <值>`；说明段末尾在 `:4062`（`phrase del --json …`）与 `:4063-4064`（`phrase export …`）之间。
- `tools/settings.cpp:868` `void writeJsonString(std::string_view text, std::ostream &out)`（`"`/`\` 转义、`<0x20` 转 `\u00xx`、UTF-8 原样）；现有 `--json` 全是单行、末尾一个 `\n`、不缩进、键序固定。
- `tools/settings.cpp` 调用点：`listConfig` 在 `:2225`、`:2327`、`:4196`；`getConfig` 在 `:2106`、`:2269`、`:4210`；`setConfig` 在 `:2090`（`setOk` 辅助）、`:4212`。
- 自检最后一项是 `:3893` `// 53. phrase add/del --json …`，`:4004` `std::filesystem::remove_all(home, ec)`，`:4005-4006` 打 `total=`/`pass=`/`fail=`。加一项后 `total` 应为 55。
- 现状实测（本机 `build/huixin-settings`）：
  - `./build/huixin-settings --selftest | tail -1` → `total=54 pass=54 fail=0`；
  - `XDG_CONFIG_HOME=<空目录> ./build/huixin-settings list | wc -l` → `22`（表头 1 + 21 个键）；
  - `XDG_CONFIG_HOME=<空目录> ./build/huixin-settings list --json` → 打 usage、`rc=2`；`get PageSize --json`、`set PageSize 7 --json` 同样 `rc=2`；
  - `XDG_CONFIG_HOME=<空目录> ./build/huixin-settings get PageSize` → `5`、`rc=0`；`set page-size 7` → 无输出、`rc=0`，再 `get PageSize` → `7`。

## 要做

1. 三个函数加 `bool json = false` 末尾参数：`listConfig(path, out, json = false)`；`getConfig(path, name, out, err, json = false)`；
   `setConfig(path, name, raw, out, err, json = false)`（`out` 插在 `err` 前；同步改 `:2090`、`:2106`、`:2225`、`:2269`、`:2327`、`:4196`、`:4210`、`:4212` 调用点，自检旧调用传 `std::cout` 或局部流即可）。
2. `main` 顶层解析改成接受 `--json`：`--json` 是布尔项、无值、可重复，可出现在位置参数之前/中间/之后，不消耗下一个参数；
   未知 `--xxx` 先打 stderr `未知参数: <arg>\n` 再 usage 退 2；位置参数个数不对（`list` 0 个、`get` 1 个、`set` 2 个）打 usage 退 2、stdout 为空。
3. `--json` 成功时 stdout 打**单行** JSON（末尾一个 `\n`、不缩进、键序固定；所有字符串走 `writeJsonString`）：
   - `list --json`：`{"entries":21,"rows":[{"key":"…","value":"…","default":"…","tip":"…"},…]}`；`entries` 为总行数，
     `rows` 顺序同 `configKeys()`，四字段取值与文本模式同一来源（`current` 读不出仍填 `?`）；
   - `get <名称> --json`：`{"key":"<canonicalKey(name)>","value":"<值>"}`（`page-size` 与 `PageSize` 都输出 `"key":"PageSize"`）；
   - `set <名称> <值> --json`：保存成功后 `{"key":"<canonicalKey(name)>","value":"<写入后的规范值>"}`——
     成功路径先 `saveConfig` 再用 `readKeyValue` 取规范值，如 `set DualTrack TRUE --json` 输出 `{"key":"DualTrack","value":"true"}`。
4. 退出码与错误路径不变：参数校验失败 / 读失败 / 写失败 → 退 1 且 stderr 原句、stdout 为空（`--json` 模式下也不打半截 JSON）；
   未知键 `未知配置项: <name>\n`、`get` 读不出 `读不出配置项: <key>\n`、写盘失败 `写不进配置: <path>\n` 一律原样。
   `--json` 不改变磁盘副作用：`set` 仍写配置文件，`list`/`get` 仍不写盘。
5. 不带 `--json` 时三个命令的 stdout、stderr、退出码一字节不变（`set` 成功 stdout 仍为空）。
6. `usage()`：`:4012-4014` 改 ``  list [--json]``、``  get <名称> [--json]``、``  set <名称> <值> [--json]``；
   说明区在 `:4062` 之后加三行：`list --json 输出单行 JSON，含 entries、rows（key、value、default、tip）；`、
   `get --json 输出单行 JSON，含 key、value；`、`set --json 输出单行 JSON，含 key、value（写入后回读的规范值）；`。
7. 自检加第 54 项（`:4002` 之后、`:4004` `remove_all` 之前），用独立夹具目录 `home + "/list-get-set-json"`（别复用旧夹具路径、不改旧断言），断言：
   - `listConfig(conf, out, true)` 输出单行、以 `\n` 结尾、`"entries":` 后数字等于 `configKeys().size()`、`"rows":[` 内 `"key":` 出现次数等于键数，
     含 `"key":"PageSize","value":"…","default":"5","tip":"每页候选数"` 片段；文本模式第一行仍为 `名称\t当前值\t默认值\t说明`；
   - `getConfig(conf, "PageSize", out, err, true)` → `{"key":"PageSize","value":"5"}\n`、`rc=0`、err 为空；
     `getConfig(conf, "page-size", …)` 同上；`getConfig(conf, "NoSuchKey", out, err, true)` → stdout 为空、`err == "未知配置项: NoSuchKey\n"`、`rc=1`；
   - `setConfig(conf, "PageSize", "7", out, err, true)` → `{"key":"PageSize","value":"7"}\n`、err 为空、`rc=0`，随后 `getConfig(..., true)` 读回 `7`；
     `setConfig(conf, "DualTrack", "TRUE", out, err, true)` → `{"key":"DualTrack","value":"true"}\n`；
     `setConfig(conf, "PageSize", "99", out, err, true)` → stdout 为空、err 非空、`rc=1`；
     文本模式 `setConfig(...)` 成功 stdout 为空、`rc=0`；
   - 含引号/反斜杠的转义断言：直接对 `writeJsonString` 的输出或用夹具配置里能带该字符的路径验证（若配置值无法造出，至少断言 `listConfig` 里 tooltip 经过 `writeJsonString`，并在文档里说明来源）。
8. 只改 `tools/settings.cpp` 与 `docs/verification/b169.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`、`docs/` 下别的文件。
- 不改 `reload` / `migrate` / `phrase` / `learn` 的现有输出格式与参数规则。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径（命令写 `$HOME` 或 `XDG_CONFIG_HOME=<临时目录>`，输出脱敏成 `~`）。

## 交付物

- `tools/settings.cpp` 上述改动。
- `docs/verification/b169.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-settings --selftest | tail -1`（应 `total=55 pass=55 fail=0`）与新增项的 `PASS` 行；
  - 临时 `XDG_CONFIG_HOME` 下的真命令原始输出（含 `rc=`）：`list --json`（可 `head -c 300` 看单行形态）、`list --json` 的行数/`entries`、`get PageSize --json`、`get page-size --json`、`set DualTrack TRUE --json` 后再 `get DualTrack --json`、`set PageSize 99 --json`（退 1、stdout 空）、`get NoSuch --json`（退 1）、`list --json extra`（退 2）、`list --foo`（`未知参数: --foo` + 退 2）、不带 `--json` 的 `list`/`get`/`set` 各一条对照；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_0.3.39_amd64.deb` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b169.md` 骨架，第 8 次之前改过 `tools/settings.cpp`。
禁止仓库外一次性脚本。

**第 10 分钟前先建 `docs/verification/b169.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
