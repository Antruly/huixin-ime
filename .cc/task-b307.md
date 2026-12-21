# 任务：主题导出/导入：huixin-theme export / import 打包分享与带体检的安装（b307，Closes #1307）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

主题现在能自建（设置中心调色板）、能体检（`huixin-theme check`），分享还只能手动打包再解压，包里缺图、色值写坏或带 `../` 路径全靠人看。本单加 `export` / `import` 两个子命令：导出先体检、按固定文件集打成 tar.gz；导入先校验成员路径与体检，通过才落到用户主题目录。需求见 #1307。

## 已核实事实

- `tools/huixin-theme` 是纯 bash（1659 行）：`packaged_themes` 六套在 :75；`theme_root`/`user_theme_root`/`conf`/`backup` 在 :80-88；`usage()` 在 :90（退出码说明在 :108）；`file_key_raw` :117；`resolve_theme()` :272（别名 `fresh`/`neon`）；`theme_dir()` :284（系统根优先，再用户根）；`json_str()` :390；`cmd_show` :409、`cmd_list` :425、`cmd_install` :469、`cmd_setup` :560、`cmd_on` :613、`cmd_off` :688、`cmd_check` :948。
- 体检复用件：`chk_record()` 在 :821，`check_theme_dir <名字> <目录>` 在 :853（逐项 `item=` 与 `chk_cur_checks` / `chk_cur_fail`，结果汇总到 `chk_total_*`）；`cmd_check` 在 :948 先清零计数器，再调 `check_theme_dir`。新命令里要自己先清 `chk_total_checks/chk_total_fail/chk_themes/chk_jthemes`。
- `selftest()` 在 :1021：临时根 `XDG_CONFIG_HOME`/`XDG_DATA_HOME`/`HUIXIN_THEME_ROOT`，沙箱 PATH 白名单在 :1045（`awk bash basename cat chmod cmp cp dirname env find grep mkdir mktemp mv od rm sed tail timeout`，**没有 `tar`/`gzip`**，加导入导出断言时要一并加进白名单）；`st_run`/`st_cli`/`st_check` 断言，末尾打 `total=… pass=… fail=…`（:1620 附近）；`--selftest` 分发在 :1625 起；主分发 `case "${1:-}"` 在 :1640 起（`check` 参数数校验 :1650）。
- `scripts/check-cli-selftest.sh` 的 tools 列表含 `huixin-theme`（:64），断言在 :150-167（`--version`/`--help`/未知参数/`--selftest`）。
- `docs/THEME.md`：§4「做一套自己的主题」在 :209，含「用设置中心生成」(:211)、「手动复制一份改」(:236)、打包说明在 :258-259（「做完想发出来，把整个文件夹打包即可…」）、「### 验一下」在 :261。
- 当前 `VERSION` 0.4.36（开工时 `cat VERSION` 现读，第三位 +1）。

## 要做

1. 在 `tools/huixin-theme` 加 `cmd_export()` 与子命令分发 `export [名字] [输出文件]`：
   - 名字走 `resolve_theme` + `theme_dir`；不给名字用 `huixin`。名字不认识退 2，目录不存在退 3（与 `check` 同口径）。
   - 导出前先体检：清计数器后调 `check_theme_dir "$name" "$dir"`，`chk_total_fail != 0` 就打印失败项（文本或 JSON 汇总）并退 1，不产包。
   - 只收 `theme.conf`、`*.png`、`*.svg`（顶层目录名为主题名，文件按字典序列出），用 `tar --sort=name --mtime='UTC 2020-01-01' --owner=0 --group=0 --numeric-owner -czf`（或等价固定元数据写法）保证同内容两次导出字节一致；gzip 层用 `GZIP=-n` / `gzip -n` 去时间戳。缺 `theme.conf` 等文件时按体检结果退 1。
   - 输出文件缺省 `./<名字>-theme.tar.gz`；文本输出 `theme=<名> file=<路径> files=<N> bytes=<N>`（`bytes` 取包文件字节数）；`--json` 输出 `{"ok":true,"theme":"…","file":"…","files":N,"bytes":N}`（键序固定，用 `json_str`）；`--quiet` 只留关键行。写包失败退 1。
2. 加 `cmd_import()` 与子命令分发 `import [--force] <文件> [名字]`：
   - 文件不是可读 gzip tar（`tar -tzf` 失败）退 2。
   - 解包前用 `tar -tzf` 逐条检查成员名：只允许 `<top>/theme.conf`、`<top>/*.png`、`<top>/*.svg` 三类；顶层只能有一个目录；拒绝绝对路径、包含 `..` 的段、符号链接/硬链接（`tar -tvzf` 首字符 `l`/`h`）与其它文件。违规打印 `error=…` 退 2，不动磁盘。
   - 解到 `mktemp -d` 临时目录（放 `${user_theme_root}` 外，如 `TMPDIR`），对解出的 `<tmp>/<top>` 清计数器后调 `check_theme_dir`；`chk_total_fail != 0` 就删临时目录（注意 `trap`/显式 `rm -rf` 仅限自己建的临时目录）并退 1，不碰 `~/.local/share/fcitx5/themes/`。
   - 目标名字：给了用给的（允许与顶层目录名不同，原样作目录名，不许含 `/`），没给取顶层目录名。目标 `user_theme_root/<名字>` 已存在且没 `--force` 退 4；`--force` 时用临时目录替换（先删旧目录再 `mv`，只在用户主题目录内）。
   - 安装成功后文本输出 `theme=<名> dir=<路径> files=<N> checks=<M> fail=0`；`--json` 输出 `{"ok":true,"theme":"…","dir":"…","files":N,"checks":M,"fail":0}`；`--quiet` 只留汇总行。`--force` 只认在文件名之前的位置（`import --force <文件> [名字]`），别处出现按名字处理报用法错。
3. `usage()` 与头注释补 `export`/`import` 两行用法、参数与退出码（0 成功；1 体检/写包/导入失败；2 用法错误或包不合法；3 主题目录不存在；4 导入目标已存在），并补进 :108 的退出码汇总行；`check`/`on`/`off`/`install`/`list`/`setup`/`show` 的输出与退出码不变。
4. `selftest()` 扩展（都走临时根，不碰真实家目录）：
   - 导出一套（如 `huixin`）到临时文件：`tar -tzf` 清单只含 `<top>/theme.conf`、两张 png、四个 svg；同命令再导一次 `cmp` 相同；
   - `import` 该包到临时 `XDG_DATA_HOME`：rc 0，`user_theme_root/<top>/theme.conf` 存在，随后 `cmd_check <名字>` 汇总 `fail=0`；
   - 坏包 1：去掉 `panel.png` 后重打包，导入退 1 且 `user_theme_root/<top>` 不存在；坏包 2：包含 `../evil`（或绝对路径）成员的 tar，导入退 2 且临时/用户主题目录无新增文件；
   - 重复导入同一包退 4；`import --force` 成功；
   - 未知名字导出退 2、不存在目录退 3（可按实际口径）、`--json` 输出 `ok` 与 rc 一致、`--quiet` 只剩关键行；
   - 在 :1045 的工具白名单加上 `tar`（及用到的 `gzip`、`wc`、`rm` 等，按实际补全）；既有断言一条不删、不改语义。
5. `docs/THEME.md` :258-259 的打包段改写成「### 分享给朋友（export / import）」小节：`huixin-theme export mytheme`、`huixin-theme import mytheme-theme.tar.gz [新名字]`、`--force`、退出码与「导入前会自动体检」；路径写 `~/.local/share/fcitx5/themes/` 口径，不写家目录绝对路径。

## 不许

- 不改 `src/`、`data/`、`CMakeLists.txt`、`tools/panel/`、`tools/settings_ui/`；只改 `tools/huixin-theme`、`docs/THEME.md`、`docs/verification/b307.md`、`VERSION`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不执行 `fcitx5`、`fcitx5-remote`、`systemctl`、`dpkg`、`apt`；不读写真实 `~/.config/fcitx5/` 与 `~/.local/share/fcitx5/`（自检一律临时根）。
- 不引入 python / jq / identify 依赖；`rm -rf` 只允许作用于脚本自己 `mktemp -d` 建出的目录，不许出现对用户目录或根的递归删除。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/huixin-theme`：`cmd_export` / `cmd_import`、`usage` 更新、selftest 新断言（含 `tar` 白名单）。
- `docs/THEME.md` §4 分享小节。
- `VERSION` 第三位 +1。
- `docs/verification/b307.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./build/huixin-theme --selftest | tail -5` 与新增 export/import 断言的 PASS 行节选；
  - 临时 `HUIXIN_THEME_ROOT` / `XDG_CONFIG_HOME` / `XDG_DATA_HOME` 下导出 + `tar -tzf` 清单 + 两次导出 `cmp` 的原始输出；
  - 导入好包（`rc=0`、随后 `check` 的 `themes=… checks=… fail=0`）、缺图坏包（`rc=1`）、`../evil` 坏包（`rc=2`）、重复导入（`rc=4`）、`--force` 成功各一段原始输出；
  - `--json` 与 `--quiet` 各一行原始输出；
  - `./scripts/check-cli-selftest.sh | tail -3` 与 `huixin-theme` 相关 PASS 行；
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 3 次。第 10 分钟前先建 `docs/verification/b307.md` 骨架，第 20 轮前改完 `cmd_export`/`cmd_import` 主体，第 40 轮前跑通 selftest。

**第 10 分钟前先建 `docs/verification/b307.md` 骨架**（节标题 + 口径写满），再动 `tools/huixin-theme`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
