# 任务：b256——huixin-theme --quiet：文本只输出一行汇总（task-b256，Closes #1153）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-theme` 的文本输出偏长：`show` 深色下多一行 `note=`，`list` 逐条打 `theme=`，`install` 逐文件打路径与 `file=`，`on`/`off` 打多行键值。脚本只要结论时得自己过滤。本单给 `huixin-theme` 补 `--quiet`，口径与既有 CLI 的 `--quiet` 一致：文本只输出汇总行，`--json` 加不加 `--quiet` 逐字节相同，退出码与错误信息不变。

## 已核实事实

- `origin/main` = `287a4a4`（`VERSION=0.3.120`；开工 `cat VERSION` 现读后第三位 +1，不照抄这里的数字）。
- `tools/huixin-theme` 是 bash 脚本（733 行），构建时由 CMake 配置到 `build/huixin-theme`：
  - `usage()` 第 73–89 行，第 75 行 `用法: huixin-theme [--json] [list|install [名字]|on [名字]|off]`，第 82 行 `  --json          单行 JSON 输出，五个入口都认`。
  - `json_mode=0` 在第 230 行；`cmd_show()` 第 232–246 行（第 242 行 `theme=`，第 243–245 行深色才打 `note=`）。
  - `cmd_list()` 第 248–288 行：循环打 `theme=… current=…`，末尾第 285 行打 `count=<n>`；无主题时第 280–283 行 stderr 打 `error=`/`hint=` 并 `return 3`。
  - `cmd_install()` 第 290–364 行：文本分支打 `theme-dir=`、`theme.conf=… ok=…`、`file=… ok=…`，缺文件时第 356–358 行打 `hint=主题文件缺失：装 huixin-ime 包，或把 data/themes/<名字> 放到 <theme_root>` 并 `return 3`；全有时 `return 0`。
  - `cmd_on()` 第 366–411 行：文本分支第 402–410 行依次打 `theme=`、`config=`、`theme-file=`、`prev=`（有备份时）、`warning=`（深色模式时）、`hint=运行 fcitx5 -rd 生效（本脚本不重启输入法）`。
  - `cmd_off()` 第 413–437 行：文本分支第 433–436 行打 `theme=`、`config=`、`restored=`、`hint=运行 fcitx5 -rd 生效（本脚本不重启输入法）`。
  - 参数解析第 699–707 行：把任意位置的 `--json` 置 `json_mode=1` 并从参数里剥掉，其余进 `json_args`，最后 `set --`；命令分派第 709 行起。
  - `--selftest` 第 439–685 行：现末行 `total=26 pass=26 fail=0`；`st_run()` 第 491–498 行只设 `json_mode=$mode`；`--version` 断言在第 670–681 行，末尾 `printf 'total=…'` 在第 683 行。
- `./build/huixin-theme --selftest` 当前末行 `total=26 pass=26 fail=0`；`./scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`./scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 当前 `./build/huixin-theme --quiet list` 把 `--quiet` 当未知命令：`error=未知参数 --quiet` + 用法，退 2。

## 要做

1. 参数解析（第 699–707 行）：像 `--json` 一样识别任意位置的 `--quiet`，置 `quiet_mode=1`（初值 0，加在第 230 行 `json_mode=0` 旁；重复出现幂等），并从参数中剥掉；`json_mode=1` 时 `--quiet` 被忽略，`--json --quiet` 与 `--json` 逐字节相同。`--selftest` 路径不变。
2. `cmd_show()`：文本且 `quiet_mode=1` 时只打 `theme=<name>\n`，跳过第 243–245 行的 `note=`；其它输出不变。
3. `cmd_list()`：文本且 `quiet_mode=1` 时跳过循环里的逐条 `theme=` 行，只打末尾 `count=<n>\n`；JSON 与无主题错误路径不变。
4. `cmd_install()`：文本且 `quiet_mode=1` 时跳过 `theme-dir=` / `theme.conf=` / `file=` 行，末尾只打一行 `themes=<n> ok=<1|0>\n`（`<n>` 是本次检查的主题数：带名字 1、不带四套；`ok=1` 当且仅当 `missing=0`）；有缺失时 `return 3` 不变，`hint=主题文件缺失：装 huixin-ime 包，或把 data/themes/<名字> 放到 <theme_root>\n` 改打到 stderr（stdout 仍只有汇总一行）。JSON 与非 quiet 文本不变。
5. `cmd_on()`：文本且 `quiet_mode=1` 时 stdout 只打 `theme=<写盘后的 Theme 值>\n`，省略 `config=`、`theme-file=`、`prev=`、`hint=`；`dark_enabled` 为真时把 `warning=UseDarkTheme=True，深色模式下实际用的是 DarkTheme\n` 打到 stderr；错误路径（退 2/3 的 stderr 文案）与 JSON 不变。
6. `cmd_off()`：文本且 `quiet_mode=1` 时 stdout 只打 `theme=<恢复后的 Theme 值>\n`，省略 `config=`、`restored=`、`hint=`；错误路径（退 4）与 JSON 不变。
7. `usage()`（第 73–89 行）：第 75 行改为 `用法: huixin-theme [--json] [--quiet] [list|install [名字]|on [名字]|off]`；在第 82 行 `--json` 说明之后相邻加一行 `  --quiet         文本只输出汇总行（show/on/off 只留 theme=，list 只留 count=，install 只留 themes=… ok=…）；JSON 不受影响`；其它行文案与顺序不动。
8. `--selftest` 在现读基数（现为 26）上新增 8 条断言（→ 34，既有 26 条全部保持 PASS）：
   - ① `show` 深色 + quiet：`theme=huixin\n`、stderr 空、rc=0；
   - ② `list` + quiet：`count=4\n`、stderr 空、rc=0；
   - ③ `install ink` + quiet（全有）：`themes=1 ok=1\n`、stderr 空、rc=0；
   - ④ `install ink` + quiet（缺 `theme.conf`）：rc=3、stdout `themes=1 ok=0\n`、stderr 为 `hint=主题文件缺失：装 huixin-ime 包，或把 data/themes/<名字> 放到 <theme_root>\n`；
   - ⑤ `on ink` + quiet（深色）：stdout `theme=huixin-ink\n`、stderr 为 `warning=UseDarkTheme=True，深色模式下实际用的是 DarkTheme\n`、rc=0，且配置文件与备份已写盘；
   - ⑥ `off` + quiet：stdout `theme=default\n`、stderr 空、rc=0，`classicui.conf` 恢复为原内容；
   - ⑦ 每个入口 `--json --quiet` 输出与单独 `--json` 逐字节相同（至少覆盖 `list`、`install`、`on`、`off`、`show`）；
   - ⑧ 重复 `--quiet`（如 `--quiet --quiet list`）与单个 `--quiet` 输出相同，且 `--quiet` 可放在命令后（如 `list --quiet`）。
9. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/huixin-theme`、`VERSION`、`docs/verification/b256.md` 之外的文件；不动既有 26 条断言的期望文案与非 quiet 输出。
- 不新增外部依赖；脚本里不调用 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b256.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/huixin-theme` 的 `--quiet` 解析、五个入口的文本分支、`usage()` 两处改动、selftest 新增断言；`VERSION` 第三位 +1。
- `docs/verification/b256.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/huixin-theme`、`docs/verification/b256.md`）；
  - `cat VERSION` 与 `./build/huixin-theme --help` 首行及 `--quiet` 说明行原文；
  - `./build/huixin-theme --selftest` 末行 `total=34 pass=34 fail=0`（或新增条数对应总数）；
  - 在临时主题根与临时 `XDG_CONFIG_HOME`/`XDG_DATA_HOME` 下，分别运行 `list --quiet`、`install --quiet`、`on ink --quiet`、`off --quiet` 与 `--json --quiet` 的原始输出，并贴出单次不带 `--quiet` 的同入口输出作对照；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–9，写明 selftest 总数与新增 8 条断言的名称。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b256.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/huixin-theme`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
