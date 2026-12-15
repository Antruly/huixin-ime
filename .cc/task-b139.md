# 任务：huixin-theme 认四套主题（多主题切换，Refs #779）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: no

本单是脚本 + 文档改动，只动 `tools/huixin-theme`、`docs/THEME.md`、`docs/verification/b139.md`。

## 背景

四套主题早就随包发了（`data/themes/` 下 `huixin`、`huixin-ink`、`huixin-ivory`、`huixin-contrast`，
`CMakeLists.txt:490-494` 全部装到 `share/fcitx5/themes/`），但 `huixin-theme` 只认一个名字，
用户装完没法用脚本切到「墨」「象牙」「高对比」。本单把脚本补成多主题，并同步 `docs/THEME.md`。

## 已核实事实

以下均在 `origin/main 555ac4c`（`VERSION=0.3.37`）上复现，路径行号即当前文件。

- `tools/huixin-theme:19` 写死 `theme_name=huixin`；`:20` `system_theme_dir=${HUIXIN_THEME_DIR:-/usr/share/fcitx5/themes/$theme_name}`。
- `theme_file()`（`:87-97`）只查 `$system_theme_dir` 与 `${data_home}/fcitx5/themes/huixin` 两处。
- `cmd_install()`（`:131` 起）只列 `$system_theme_dir` 下文件；`cmd_on()`（`:158` 起）只写 `$theme_name`；`cmd_off()`（`:189` 起）按 `${config_home}/huixin/theme.prev` 恢复。
- 参数分派（`:207-224`）：`""` / `install` / `on` / `off` / `-h|--help|help`，其它一律 `error=未知参数 %s` + exit 2。
- 现有退出码：2 用法 / 3 主题文件缺失 / 4 没有 `theme.prev` 备份。这套码不要改。
- `data/themes/` 现有四套：`huixin`（墨字象牙底）、`huixin-ink`（深底宣纸字）、`huixin-ivory`（浅中性底）、`huixin-contrast`（纯黑白 + 明黄高亮，`Name=Huixin Contrast`）。
- `docs/THEME.md:32-34` 只有 `install` / `on` / `off` 三种调用；`:43-45` 说明只写 `Theme=` 一行、备份在 `~/.config/huixin/theme.prev`。
- 现状实测（未改动代码上就是红的，照抄可复现）：

```text
$ env XDG_CONFIG_HOME=$S/cfg HUIXIN_THEME_ROOT=$S/root ./tools/huixin-theme list
error=未知参数 list
用法: huixin-theme [install|on|off]
exit=2

$ env XDG_CONFIG_HOME=$S/cfg HUIXIN_THEME_ROOT=$S/root ./tools/huixin-theme on huixin-ink
theme=huixin
config=$S/cfg/fcitx5/conf/classicui.conf
theme-file=/usr/share/fcitx5/themes/huixin/theme.conf
prev=default
exit=0
```

第二条要注意：`on` 只取 `$1`，第二个参数被**静默丢掉**——用户以为切到了「墨」，
实际 `classicui.conf` 里写的是 `Theme=huixin`（且脚本根本不认 `HUIXIN_THEME_ROOT`，
上面那行 `theme-file=` 读到的是本机已装的旧包路径）。这是本单要修的主症状。

## 要做

1. **主题根与名字解析**（只改 `tools/huixin-theme`）：新增 `HUIXIN_THEME_ROOT`，默认 `/usr/share/fcitx5/themes`；
   兼容 `HUIXIN_THEME_DIR`——设了它就取 `dirname` 作为根（旧调用形态 `HUIXIN_THEME_DIR=/tmp/x/huixin` 自然成立）。
   名字别名：`ink`→`huixin-ink`、`ivory`→`huixin-ivory`、`contrast`→`huixin-contrast`，其余名字原样当目录名。
   头部注释（`:12-16`）同步写清这两个变量。
2. **`huixin-theme list`**：遍历根目录与 `${data_home}/fcitx5/themes` 下每个带可读 `theme.conf` 的子目录，
   每行 `theme=<目录名> name=<theme.conf 的 Name=> path=<theme.conf 路径> current=0|1`，
   当前项判定用已有的 `effective_theme`（`UseDarkTheme=True` 时按 `DarkTheme`），末尾一行 `count=<n>`；一套都没有时 exit 3。
3. **`huixin-theme on [名字]`**：无参数等价 `on huixin`，输出格式保持现有字段（`theme=` / `config=` / `theme-file=` / `prev=`），
   备份规则不变（只在 `Theme=` 当前值不等于目标名时写 `theme.prev`，连续 `on` 不覆盖备份）。
   未知名字 → exit 2 且打印 `error=未知主题 <名字>` 与 `hint=可选：list` 看现有清单；主题文件缺失 → exit 3。
4. **`huixin-theme install [名字]`**：无参数检查四套（`huixin` / `huixin-ink` / `huixin-ivory` / `huixin-contrast`），
   每套一段 `theme-dir=<dir>` + `theme.conf=… ok=1|0` + `file=… ok=1|0`；带名字只查那一套。缺任何一项 exit 3。
5. **`docs/THEME.md`**：在第 2 节后面加一小节「换一套配色」，给出 `huixin-theme list`、`huixin-theme on ink`、
   `huixin-theme off` 三条命令与四套主题的中文名；不改第 3–5 节。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不动 `src/`、`data/`、`CMakeLists.txt`、`scripts/`、`VERSION`（本单不改引擎，不升版本号）。
- 不改 `off` 的退出码与恢复语义，不删 `HUIXIN_THEME_DIR` 兼容。
- 不在脚本里重启输入法、不调用 `fcitx5` / `dpkg` / `apt` / `systemctl`。
- 验证一律用临时 `XDG_CONFIG_HOME`，不许碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/huixin-theme`：上面第 1–4 条。
- `docs/THEME.md`：「换一套配色」小节。
- `docs/verification/b139.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改动前在 `origin/main` 上跑 `list` / `on huixin-ink` 的红（exit 2）；
  - 用临时根（`cp -r data/themes/huixin* /tmp/b139-root/`）+ 临时 `XDG_CONFIG_HOME` 跑
    `list`、`on ink`、`on contrast`、`off`、`on 不存在的名字`、`install`、无参数 `huixin-theme` 的逐条原始输出与 exit code；
  - `bash -n tools/huixin-theme; echo exit=$?`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 1 次（本单不改 C++，`./scripts/build.sh` 只用来证明没收坏构建）。

**第 3 次 Bash 之前先建 `docs/verification/b139.md` 骨架**，第 8 次之前改过 `tools/huixin-theme`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
