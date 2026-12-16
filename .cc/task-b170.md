# 任务：huixin-settings reload/migrate 加 `--json`（task-b170，Closes #881）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

b158–b169 已把 `huixin-settings` / `huixin-dict` 其它子命令接上 `--json`，只剩顶层 `reload` 与 `migrate` 还只能解析中文文本。本单补这两个命令的 `--json`，只改 `tools/settings.cpp` 与 `docs/verification/b170.md`，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 33d8348`（`VERSION=0.3.39`）上核对。

- `tools/settings.cpp:768-781` `std::vector<std::string> reloadCommand(std::string_view pathEnv)`：PATH 里有 `fcitx5-remote` 返回 `{"fcitx5-remote","-r"}`，否则有 `dbus-send` 返回六参数 argv，都没有返回空。
- `tools/settings.cpp:783-821` `int reloadConfig(std::ostream &out, std::ostream &err)`：argv 为空 → `err << "找不到 fcitx5-remote 或 dbus-send；请重启 fcitx5 使配置生效。\n"` 退 `kExitFail`；成功路径先 `out << "执行: " << joinArgs(argv) << '\n'` 再 `fork`/`execvp`/`waitpid`；子进程失败 → `err << "reload 命令执行失败；请重启 fcitx5 使配置生效。\n"` 退 `kExitFail`；成功退 `kExitOk`。
- `tools/settings.cpp:4395-4400` `main` 分派 `reload`：`if (argc != 2) { usage(std::cerr); return kExitUsage; } return reloadConfig(std::cout, std::cerr);`。
- `tools/settings.cpp:825-840` `migrateGuide(out)` 文本；`:843-879` `int runMigrate(const MigrateOptions &options, std::ostream &out, std::ostream &err)` 成功时 `out << "choices=" << result.choices << " ngram=" << result.ngram << " words=" << result.words << '\n'`；`to` 为空退 `kExitUsage`、`--apply` 且配置 `Migration` 未开退 `kExitFail`（stderr `迁移开关未开；先运行 huixin-settings set Migration true\n`）、`runImport` 失败退 `kExitUsage` 并打 `reason`。
- `tools/settings.cpp:881-930` `runMigrateArgs`：**不认 `--json`**，落到末尾 `std::cerr << "未知参数: " << arg << '\n'` + `migrateGuide(std::cerr)` 退 `kExitUsage`；`MigrateOptions`（`:836-841`）只有 `from`/`to`/`apply`/`help` 四个字段。
- `tools/settings.cpp:4179-4240` `usage()`：`:4184` `  reload\n`、`:4185` `  migrate --from <目录> [--to <数据根>] [--apply]\n`；说明段末尾在 `:4225-4227` 三行（`phrase del --json` / `list --json` / `get --json` / `set --json` 之后）。
- `tools/settings.cpp:4171` 是当前最后一项自检 `harness.check("list/get/set --json", …)`，`:4173` `std::filesystem::remove_all(home, ec);`，`:4174-4175` 打 `total=`/`pass=`/`fail=`。加一项后 `total` 应为 56。
- `tools/settings.cpp:868` `void writeJsonString(std::string_view text, std::ostream &out)`（`"`/`\` 转义、`<0x20` 转 `\u00xx`、UTF-8 原样）；现有 `--json` 全是单行、末尾一个 `\n`、不缩进、键序固定。
- 自检现有 `tinyImportDir()` 夹具（`:2464-2515` 第 14–16 项）可以直接喂 `runMigrate`；`runMigrate` 跑干跑时目标根不会被创建。
- 现状实测（本机 `build/huixin-settings`，基于 `33d8348`）：
  - `./build/huixin-settings --selftest | tail -1` → `total=55 pass=55 fail=0`；
  - `./build/huixin-settings reload --json` → 打 usage、`rc=2`、stdout 为空；
  - `./build/huixin-settings migrate --from /nonexistent --json` → stderr `未知参数: --json` + 引导、`rc=2`、stdout 为空。

## 要做

1. 加一个只负责写 JSON 的辅助函数（放在 `reloadConfig` 前）：
   `void writeReloadJson(const std::vector<std::string> &argv, std::ostream &out)` 输出
   `{"command":["…","…"],"reloaded":true}\n`，每个 argv 元素走 `writeJsonString`，逗号分隔、键序固定。
   把 `reloadConfig` 签名改成 `int reloadConfig(std::ostream &out, std::ostream &err, bool json = false)`：
   - `json=false`：行为、stdout、stderr、退出码逐字节不变（仍先打 `执行: …`）；
   - `json=true`：成功路径（waitpid 且退出码 0）才调 `writeReloadJson` 打一行；失败路径（找不到命令 / fork / exec / 子进程非 0）**stdout 为空**，stderr 原句不变，退出码不变。
2. `reload` 分派改成接受 `--json`：`argc == 2` 或 `argc == 3 && argv[2] == "--json"` 才执行；其它参数仍打 usage 退 `kExitUsage`（不带 `--json` 的旧行为一字节不变）。
3. `MigrateOptions` 加 `bool json = false;`；`runMigrate` 成功路径（`runImport` 成功后）按 `options.json` 分支：
   - `json=false` 照旧 `choices=… ngram=… words=…\n`；
   - `json=true` 输出单行 `{"choices":<N>,"ngram":<N>,"words":<N>,"apply":false}\n`（`--apply` 时 `apply` 为 `true`，字段顺序固定、无空格）。
   - 所有错误路径（找不到数据目录 / 开关未开 / `runImport` 失败）在 `--json` 下也不打半截 JSON：stdout 为空，stderr 原句，退出码不变。
4. `runMigrateArgs` 加 `--json` 分支（布尔项、无值，可出现在任意位置、不消耗下一个参数）设 `options.json = true`；未知参数与 `--help` 行为不变（`--help` 仍打引导退 `kExitUsage`）。
5. `usage()`：`:4184` 改 `  reload [--json]\n`、`:4185` 改 `  migrate --from <目录> [--to <数据根>] [--apply] [--json]\n`；
   说明区末尾（`:4225-4227` 之后）加两行：
   `reload --json 输出单行 JSON，含 command（argv 数组）、reloaded；`、
   `migrate --json 输出单行 JSON，含 choices、ngram、words、apply；`。
6. 自检加第 55 项（放在 `:4171` 之后、`:4173` `remove_all` 之前），用独立夹具目录 `home + "/reload-migrate-json"`（别复用旧夹具路径、不改旧断言），断言：
   - `writeReloadJson({"fcitx5-remote","-r"}, out)` → `{"command":["fcitx5-remote","-r"],"reloaded":true}\n`；含引号/反斜杠的 argv 元素转义正确（如 `a"b\c` → `"a\"b\\c"`）；
   - `migrate` 干跑 `MigrateOptions{from=tinyImportDir(), to=dir + "/dry", json=true}` → `out == "{\"choices\":3,\"ngram\":2,\"words\":3,\"apply\":false}\n"`、err 为空、`rc==0`、目标根不存在；
   - 同一夹具 `json=false` 输出仍为 `"choices=3 ngram=2 words=3\n"`；
   - `apply=true, json=true` 且配置 `Migration true`（用 `setOk` 打开）→ `out == "{\"choices\":3,\"ngram\":2,\"words\":3,\"apply\":true}\n"`、`rc==0`、`learning/weights.tsv` 与 `learning/ngram.tsv` 存在；
   - `apply=true, json=true` 且 `Migration` 关 → stdout 为空、err 含 `set Migration true`、`rc==kExitFail`、目标根不存在；
   - 自检**不得**调用会 `fork`/`exec` 的 `reloadConfig`（不设真 PATH 测试成功路径，避免执行 `fcitx5-remote`/`dbus-send`）。
7. 只改 `tools/settings.cpp` 与 `docs/verification/b170.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`、`docs/` 下别的文件。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径（命令写 `$HOME` 或临时目录，输出脱敏成 `~`）。

## 交付物

- `tools/settings.cpp` 上述改动。
- `docs/verification/b170.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-settings --selftest | tail -1`（应 `total=56 pass=56 fail=0`）与新增项的 `PASS` 行；
  - 用临时 PATH 桩（在临时目录放一个 `exit 0` 的 `fcitx5-remote` 可执行脚本，并把临时目录放 PATH 最前）跑 `reload --json` 与 `reload` 的原始输出与 `rc=`；再把桩改成 `exit 1` 跑一次 `reload --json`（stderr 原句、stdout 空、`rc=1`）；再清空 PATH 跑一次 `reload --json`（`找不到 fcitx5-remote 或 dbus-send`、`rc=1`）。**不得**在真实 PATH 下执行 `reload`；
  - 临时 `XDG_CONFIG_HOME`/数据根下真命令原始输出（含 `rc=`）：`migrate --from <夹具> --to <临时根> --json`（干跑，`apply:false`、目标根不存在）、带 `--apply` 且未开开关（`rc=1`、stdout 空）、`set Migration true` 后 `migrate --from <夹具> --to <临时根> --apply --json`（`apply:true`、文件落盘）、同参数不带 `--json` 的对照、`migrate --from <夹具> --json --bogus`（退 2）；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_0.3.39_amd64.deb` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b170.md` 骨架，第 8 次之前改过 `tools/settings.cpp`。
禁止仓库外一次性脚本（测试夹具与桩用 `build/` 或临时目录里的普通命令即可）。

**第 10 分钟前先建 `docs/verification/b170.md` 骨架**（节标题 + 口径写满），再动 `tools/settings.cpp`。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
