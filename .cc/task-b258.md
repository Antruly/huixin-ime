# 任务：b258——huixin-panel --status --json：单行 JSON 输出（task-b258，Closes #1160）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-panel --status` 已能不开窗查询是否在运行，但只输出文本行 `running=1` / `running=0`，脚本要机读还得自己切字符串。本单补 `--status --json`：同时给 `--status` 与 `--json` 时输出单行 JSON `{"running":1}` 或 `{"running":0}`，退 0；行为其余部分（单实例锁口径、不建目录、不需要 `DISPLAY`）与文本模式一致。

## 已核实事实

- `origin/main` = `8172fe8`（b257 已合，`VERSION=0.3.123`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（应为 `0.3.123` → `0.3.124`）。
- `tools/panel/main.cpp` 第 23–34 行 `usage()`（第 25 行 `--version`，第 26 行 `--status`，第 33 行 `-h, --help`）；第 74–80 行 `--version` 预扫（命中打版本行退 0）；第 81–107 行解析循环（第 85 行 `--help`、第 89–92 行 `--status`、第 93–100 行 `--selftest`、第 101–106 行 `parseMode`/未知参数退 2）；第 109–125 行 `--status` 分派：第 109 行 `if (status && options.mode != Mode::Run)` 退 2；第 114–117 行 `--help` 优先打帮助退 0；第 118–124 行打 `running=1|0` 退 0。
- `tools/panel/panel.h` 已有 `bool panelRunning(const QString &lockPath);`，`tools/panel/panel.cpp` 已实现（锁文件不存在返回 false 不 `mkpath`；存在时 `QLockFile` `setStaleLockTime(30 * 1000)` + `tryLock(0)`）。本单不改 `panel.h` / `panel.cpp`，也不用改 `CMakeLists.txt`。
- 当前行为（`origin/main` 构建产物）：`env -u DISPLAY ./build/huixin-panel --status --json` 走未知参数：stdout 零字节、stderr 570 字节用法、退 2；`./build/huixin-panel --version` 输出 `huixin-panel 0.3.123`；空 `XDG_CACHE_HOME` 下 `env -u DISPLAY ./build/huixin-panel --status` 输出 `running=0`、退 0。
- `./scripts/check-cli-selftest.sh` 当前末行 `total=36 pass=36 fail=0`；`bash scripts/check-deb.sh build/huixin-ime_<版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `tools/panel/main.cpp` `usage()`：在 `--status` 行（第 26 行）之后加一行 `  --json             配合 --status 输出单行 JSON（{"running":1|0}）\n`，其余行文案与顺序不动。
2. `tools/panel/main.cpp` 解析循环：新增 `bool json = false;`（与 `status` 声明放一起，第 82 行旁）；在 `--status` 分支之后加 `if (std::strcmp(arg, "--json") == 0) { json = true; continue; }`；重复 `--json` 幂等，顺序不限。
3. `tools/panel/main.cpp` 分派（第 109–125 行一带），优先级写死为：
   - `--version` 预扫保持最前（`--version --status --json` 只打版本行退 0）。
   - `if (json && !status) { usage(std::cerr); return kExitUsage; }`（单独 `--json`、`--json --show`、`--json --selftest` 等一律退 2、stdout 零字节）。
   - `status && options.mode != Mode::Run`（含 `--status --json --show` / `--status --json --selftest`）仍退 2、stdout 零字节。
   - `status` 分支内先判 `options.help`：`--status --json --help` 与 `--status --help` 一样打帮助退 0、stdout 无 `running=`；否则 `json` 时打 `{"running":<1|0>}\n`，非 `json` 时仍打 `running=<1|0>\n`，都退 0。
   - `--status=1`、`--json=1` 仍落未知参数退 2、stdout 零字节。
4. `--status --json` 与 `--status` 共用同一判定（`panelRunning(panelLockPath())`）与只读语义：不 `mkpath`、不建配置/缓存目录、不碰 socket，不需要 `DISPLAY`。
5. `--selftest` 六字段输出与退出码、纯文本 `--status` 输出与退出码全部不变（`--selftest` 不新增字段，也不必把 `--json` 折进 selftest）。
6. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/panel/main.cpp`、`VERSION`、`docs/verification/b258.md` 之外的文件；不改 `panel.h`/`panel.cpp`、窗口逻辑、锁/socket/D-Bus 代码。
- 不启动 `huixin-panel` 真窗口（只允许 `--version`/`--status`/`--selftest`/`--help` 与错误路径），不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b258.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/panel/main.cpp` 的 `--json` 解析、分派、优先级与用法行；`VERSION` 第三位 +1。
- `docs/verification/b258.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b258.md`、`tools/panel/main.cpp`）；
  - `cat VERSION` 与 `./build/huixin-panel --help` 全文（含 `--json` 行）；
  - 空临时 `XDG_CACHE_HOME=<tmp>/cache`（目录不存在）下 `env -u DISPLAY ./build/huixin-panel --status --json`：stdout 单行 `{"running":0}`、退 0，随后 `find <tmp>` 为空（没有生成任何目录/文件）；同根 `--status` 仍输出 `running=0`；
  - 临时 `XDG_CACHE_HOME` 下造持锁夹具（锁文件内容含存活 PID 与本机 hostname，或最小持锁进程；命令原文贴出、路径脱敏）后：`--status --json` 输出 `{"running":1}`、退 0，释放锁后变回 `{"running":0}`；`--status` 同步变 `running=1|0`；
  - `--json`（不带 `--status`）、`--json --show`、`--json --selftest`、`--status --json --show`、`--status --json --selftest`、`--status=1`、`--json=1`：均退 2、stdout 零字节；前五种 stderr 首行 `用法: huixin-panel [选项]`；
  - `--status --json --help` 与 `--status --help`：打帮助、退 0、stdout 无 `running=`；`--version --status --json` 只打版本行、退 0；
  - `./build/huixin-panel --selftest`：六字段输出与退出码 0、与改动前相同；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–6。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b258.md` 骨架**（节标题 + 口径写满），再改 `tools/panel/main.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
