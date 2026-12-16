# 任务：huixin-theme 加 `--json`（task-b172，Closes #887）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

b155–b170 已把 `huixin-dict`、`huixin-import`、`huixin-learn-report`、`huixin-doctor`、`huixin-settings` 全部子命令接上 `--json`，只剩 `huixin-theme` 还是纯文本 `key=value` 行：`list --json` 被静默忽略照旧打文本，`huixin-theme --json` 直接报未知参数退 2。本单补 `--json`，只改 `tools/huixin-theme`、`docs/THEME.md`、`docs/verification/b172.md`，不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 9b335c3`（`VERSION=0.3.39`）上核对并实测。脚本没有 `--json` 字样（`grep -n json tools/huixin-theme` 无输出）。

- `tools/huixin-theme`（328 行 bash 脚本）：
  - `:25-38` 环境：`theme_root` 取 `HUIXIN_THEME_ROOT` / `HUIXIN_THEME_DIR` 上级 / `/usr/share/fcitx5/themes`；`config_home=${XDG_CONFIG_HOME:-${HOME}/.config}`；`data_home=${XDG_DATA_HOME:-${HOME}/.local/share}`；`conf=${config_home}/fcitx5/conf/classicui.conf`；`backup=${config_home}/huixin/theme.prev`；
  - `:40-51` `usage()` 打用法，当前第一行是 `用法: huixin-theme [list|install [名字]|on [名字]|off]`；
  - `:176-181` `cmd_show()`：打 `theme=<effective_theme>`，`UseDarkTheme=True` 时再打一行 `note=…`；
  - `:183-210` `cmd_list()`：每个主题打 `theme=… name=… path=… current=1|0`，末尾 `count=N`；`count=0` 时 stderr 两行 `error=` / `hint=` 退 3；
  - `:212-248` `cmd_install()`：`theme-dir=`、`theme.conf=<路径> ok=1|0`、每个其余文件 `file=<名字> ok=1|0`，有缺失时 stderr `hint=` 退 3；
  - `:250-282` `cmd_on()`：未知主题 stderr `error=未知主题 …` + `hint=` 退 2，主题目录在但无 `theme.conf` 退 3；成功打 `theme=`、`config=`、`theme-file=`、有备份时 `prev=`、`warning=…`（深色时）、末行 `hint=运行 fcitx5 -rd 生效…`；
  - `:284-301` `cmd_off()`：无备份或备份为空 stderr `error=…` + `hint=` 退 4；成功打 `theme=`、`config=`、`restored=`、末行 `hint=…`；
  - `:304-327` 参数分派只认 `case "${1:-}"`：`list`/`install`/`on`/`off` 取 `${2:-}`，多余参数被忽略；`*` 分支 stderr `error=未知参数 $1` + `usage >&2` 退 2。
- 现状实测（`XDG_CONFIG_HOME=<临时>/c XDG_DATA_HOME=<临时>/d HUIXIN_THEME_ROOT=$PWD/data/themes tools/huixin-theme …`，临时目录下 `classicui.conf` 写 `Theme=huixin`）：
  - `list` → 四行 `theme=… name=… path=… current=…` + `count=4`，`rc=0`；
  - `list --json` → 与 `list` 逐字节相同的文本，`rc=0`（`--json` 被忽略）；
  - `--json`（无子命令）→ stderr `error=未知参数 --json` + usage，`rc=2`，stdout 空。
- `tools/huixin-theme` 由 `CMakeLists.txt:498` `install(PROGRAMS tools/huixin-theme …)` 装到 `usr/bin/huixin-theme`；`scripts/check-deb.sh:86,103-106` 查可执行位；没有自检入口（无 `--selftest`）。
- `docs/THEME.md` 现有用法段只列文本命令（`:24` `huixin-theme install`、`:32-34` `on/off/无参数`、`:68-84` `list` / `on ink` 等）。

## 要做

1. 参数解析改成先摘出 `--json`（可出现在子命令前后任意位置，出现多次只算一次），其余位置参数按现有语义分派（`list` / `install [名字]` / `on [名字]` / `off` / 无参数）。`--json` 本身不算名字；`on --json ink` 与 `on ink --json` 都必须等价于 `on ink`。
2. 五个入口加 `--json` 分支，输出单行 JSON、末尾一个 `\n`、不缩进、键序固定、字段间无空格；字符串值里的 `\` 与 `"` 按 JSON 转义（写一个 bash 小函数，别散在各处）：
   - show（无参数 + `--json`）：`{"theme":"<生效主题>","use_dark_theme":false|true}`，`theme` 与 `effective_theme()` 同口径（`UseDarkTheme=True` 时取 `DarkTheme`）；
   - list：`{"count":N,"themes":[{"theme":…,"name":…,"path":…,"current":true|false},…]}`，顺序与文本模式一致（系统根在前、用户根在后，同名只留第一份）；`count=0` 仍走错误路径；
   - install：`{"ok":true|false,"themes":[{"theme":…,"theme_dir":…,"theme_conf":…,"conf_ok":true|false,"files":[{"name":…,"ok":true|false},…]},…]}`，`files` 不含 `theme.conf`、顺序与文本模式一致；有缺失时 `ok=false` 且仍退 3；
   - on：成功 `{"theme":…,"config":…,"theme_file":…,"prev":…,"warning":…}`，无备份时省略 `prev` 键，`UseDarkTheme=True` 时才带 `warning`；文本模式那行 `hint=运行 fcitx5 -rd 生效…` 不进 JSON；
   - off：成功 `{"theme":…,"config":…,"restored":…}`。
3. 错误路径（未知参数 / 未知主题 / 缺 theme.conf / list 无主题 / 无备份 / 空备份）：`--json` 下 stdout 为空、stderr 原句与文本模式逐字节相同、退出码不变，绝不打半截 JSON。
4. 不带 `--json` 时所有入口的 stdout、stderr、退出码、写盘内容（`classicui.conf`、`theme.prev`）逐字节不变。
5. `usage()` 补 `--json`：首行加 `[--json]`，说明列一行 `--json  单行 JSON 输出，五个入口都认`（文本与含义自定，但别出现工具名）。
6. 加 `--selftest` 入口（与 `huixin-settings --selftest` 同风格）：整个自检在 `mktemp -d` 的临时目录里用环境变量覆盖 `XDG_CONFIG_HOME` / `XDG_DATA_HOME` / `HUIXIN_THEME_ROOT`，**不得读写真实 `~/.config` 或 `~/.local`**；至少覆盖：show 文本与 JSON（含 `UseDarkTheme=True` 时取 `DarkTheme`）、list 文本与 JSON（四套主题、current 标记）、install 文本与 JSON（全有 / 缺一个文件两态）、on 文本与 JSON（首次记录 prev、连切不覆盖备份、未知主题退 2）、off 文本与 JSON（无备份退 4、恢复 prev 后 `Theme=` 回到原值、`classicui.conf` 其它键与段序不变）；每条断言打印 `PASS` / `FAIL` 行，末尾一行 `total=<N> pass=<N> fail=<N>`，全过退 0、有失败退 1。自检不得调用 `fcitx5` / `dpkg` / `apt` / `systemctl`。
7. `docs/THEME.md` 加一小节「JSON 输出」：五行内的示例（show / list / install / on / off 的 `--json` 命令与一行输出样例，路径用 `~/…` 或 `/usr/share/…`）。
8. 只改 `tools/huixin-theme`、`docs/THEME.md`、`docs/verification/b172.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`、其它 `docs/*`。
- 不改文本模式的任何输出、退出码与写盘行为（含 `write_theme`、`conf_value`、`effective_theme`）。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：夹具放临时目录（`/tmp/…` 或 `$(mktemp -d)`，不要放 `~/.hermes/…`），贴输出时把 `$HOME` 开头的路径改写成 `~` 并注明已脱敏。

## 交付物

- `tools/huixin-theme` 上述改动；`docs/THEME.md` 的 JSON 小节。
- `docs/verification/b172.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./tools/huixin-theme --selftest | tail -1`（应 `total=N pass=N fail=0`）与其中至少 4 条 `PASS` 原始行；
  - 临时夹具（`/tmp/…`，里面放一份 `classicui.conf` 与 `data/themes` 的拷贝，环境变量 `XDG_CONFIG_HOME` / `XDG_DATA_HOME` / `HUIXIN_THEME_ROOT` 都指过去）下真命令原始输出与 `rc=`：`list` 对照 `list --json`、`--json`、`on ink` 对照 `on ink --json`、`on --json ink`、`off` 对照 `off --json`、`install ink` 对照 `install ink --json`、未知主题 `on nope --json`（stdout 空、`rc=2`）、无备份 `off --json`（`rc=4`）；
  - 文本模式回归：改动前后各跑一遍 `list` / `on ink` / `off` / `install`，贴 `sha256sum` 对照（`classicui.conf` 与输出文件各一行），证明逐字节相同；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_0.3.39_amd64.deb` 末尾汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b172.md` 骨架，第 8 次之前改过 `tools/huixin-theme`。
禁止仓库外一次性脚本（夹具用 `mktemp -d` 与普通命令，不要写分析脚本）。

**第 10 分钟前先建 `docs/verification/b172.md` 骨架**（节标题 + 口径写满），再动 `tools/huixin-theme`。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
