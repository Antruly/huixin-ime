# 任务：主题体检：huixin-theme check 校验主题文件、必填色值与当前 Theme 是否有效（b306，Closes #1304）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

主题已有六套 + 设置中心生成的自定义主题 + 用户手改的副本。改坏一个色值、少一张 png、`Image=` 指空、`Theme=` 写成已删主题，都要等切过去看到候选窗变白才发现。本单给 `huixin-theme` 加只读的 `check` 子命令，一次验完主题目录与当前 `classicui.conf` 引用，失败项带 `hint=` 可定位。需求原文见 #1304（接续已撤销的 #1300）。

## 已核实事实

- `tools/huixin-theme` 是纯 bash（1291 行）：`packaged_themes="huixin huixin-ink huixin-ivory huixin-contrast huixin-fresh huixin-neon"`（:74）；`theme_root` 取 `HUIXIN_THEME_ROOT` / `HUIXIN_THEME_DIR` 上级 / 默认 `/usr/share/fcitx5/themes`（:76-82）；`user_theme_root=${data_home}/fcitx5/themes`（:84）；`conf=${config_home}/fcitx5/conf/classicui.conf`（:86）。
- 现成 helper：`file_key_raw <file> <key>`（只读顶层键，`:112-130`）、`json_str`（JSON 字符串转义）、`json_mode` / `quiet_mode`（由全局参数循环设：`--json` / `--quiet` 可放任意位置，主入口 `case "${1:-}"` 在 :1245 起）；`resolve_theme()` 在 :269（别名 `fresh→huixin-fresh`、`neon→huixin-neon` 在 :274-275，未知名字原样返回）；`theme_dir()` 在 :281（先看系统根再看用户根）。
- 现有子命令：`cmd_show` :406、`cmd_list` :422、`cmd_install` :466、`cmd_setup` :557、`cmd_on` :610、`cmd_off` :685；`usage()` 在 :89（退出码说明在 :106）。
- `selftest()` 在 :744，用临时 `XDG_CONFIG_HOME`/`XDG_DATA_HOME`/`HUIXIN_THEME_ROOT` 造夹具，`st_run`/`st_cli`/`st_check` 断言，末尾打 `total=… pass=… fail=…`（:1230）；`--selftest` 分发在 :1237。
- `scripts/check-cli-selftest.sh` 的 tools 列表含 `huixin-theme`（:64），对它有 5 条断言（:150-167，含 `--version` / `--help` / 未知参数 / `--selftest` 新断言）。
- 主题文件构成（`data/themes/*/`）：`theme.conf` + `panel.png`（48×48）+ `highlight.png`（48×48）+ `arrow.svg` / `next.svg` / `prev.svg` / `radio.svg`。`theme.conf` 必填段键：`[InputPanel]` 的 `NormalColor`/`HighlightCandidateColor`/`HighlightBackgroundColor`/`CandidateLabelColor`，`[InputPanel/Background]` 的 `Color`/`BorderColor`，`[InputPanel/Highlight]` 的 `Color`；值形如 `#F4EEE2`。`Image=` 行引用 png/svg 文件名（`panel.png`、`highlight.png`、`prev.svg`、`next.svg`、`radio.svg`、`arrow.svg`）。
- `docs/THEME.md` 的 §4「做一套自己的主题」在 :209（含「用设置中心生成」「手动复制一份改」两小节），§5 从 :261 起。
- 当前 `VERSION` 0.4.35（开工时 `cat VERSION` 现读，第三位 +1）。

## 要做

1. 在 `tools/huixin-theme` 加 `cmd_check()` 与子命令分发 `check [名字|目录]`：
   - 不带参数：查 `packaged_themes` 六套 + 当前配置引用。带名字（含 `fresh`/`neon` 别名）：只查那一套 + 当前配置引用；参数是已存在目录时按该目录单查一套（`theme` 取目录 basename），不查配置引用之外的主题。
   - 每套四类项，逐项一行：`item=<名字> ok=1|0`（失败追加 ` hint=<原因>`）：
     - `theme.conf` 可读，且上述 8 个必填色键都在对应段内、值匹配 `^#[0-9A-Fa-f]{6}$`（按段解析，别把段内同名键读错段；缺失/非法各给出可读 hint）；
     - `Image=` 引用的 png（`[InputPanel/Background]` 与 `[InputPanel/Highlight]` 两处，缺省按 `panel.png` / `highlight.png`）存在可读，且文件头 8 字节是 PNG 签名 `89 50 4E 47 0D 0A 1A 0A`、IHDR 宽高（第 16–23 字节大端 32 位）为 48×48 —— 纯 bash 读字节（`od -An -tu1 -N24` 或 `xxd`，不依赖 python/identify/jq）；
     - `prev.svg` / `next.svg` / `radio.svg` / `arrow.svg` 存在且非空（`-s`）。
   - 当前配置检查（`conf` 的顶层 `Theme=`）：空或 `default` 算通过；否则主题目录必须存在于 `theme_root/<名>` 或 `user_theme_root/<名>`，否则 `item=config ok=0 hint=…` 并计 fail。顶层 `UseDarkTheme=True` 时额外打一行 `warn=UseDarkTheme=True 实际会用 DarkTheme`（不影响退出码）。
2. 输出契约：
   - 文本模式末尾汇总 `themes=<N> checks=<M> fail=<F>`；
   - `--quiet` 只输出这一行汇总（JSON 不受 quiet 影响，与其它子命令一致）；
   - `--json` 单行 JSON：`{"ok":true|false,"themes":[{"theme":"…","dir":"…","checks":N,"fail":F,"items":[{"name":"…","ok":true|false}]}],"summary":{"themes":N,"checks":M,"fail":F}}`（失败项可带 `"hint":"…"`；键序固定，用 `json_str` 转义）；
   - 退出码：全过 0；有失败 1；名字不认识或用法错误 2；单查的主题目录不存在 3。
3. `usage()` / 头注释 / 帮助文案补 `check [名字|目录]` 与退出码说明；不改 `on`/`off`/`install`/`list`/`setup`/`show` 的现有输出与退出码。
4. `selftest()` 扩展：在现有临时主题夹具基础上加 check 断言（都走假 `HUIXIN_THEME_ROOT` 与临时 `XDG_CONFIG_HOME`，不碰真实家目录）：
   - 六套齐全夹具 `check` 通过（rc 0，汇总 `fail=0`）；
   - 删掉 `panel.png`、把 `highlight.png` 换成 16×16、`theme.conf` 删 `BorderColor`、`NormalColor` 写成 `red` 四种坏夹具各自 `fail>=1` 且 rc 1；
   - `classicui.conf` 顶层 `Theme=不存在` → 配置项 `ok=0` 且 rc 1；`Theme=default` → 通过；`UseDarkTheme=True` → 出 `warn=` 行且 rc 0；
   - 单查不存在名字 rc 2（或 3，按上面退出码：名字不认识 2、目录路径不存在 3）；`--json` 输出可被解析且 `ok` 与 rc 一致；`--quiet` 只剩汇总行；
   - 既有断言一条不删、不改语义。
5. `docs/THEME.md` §4 末尾加「### 验一下」一小节：`huixin-theme check my-theme` 用法、检查项列表、退出码、`--json`/`--quiet` 示例（写成 `~/.local/share/fcitx5/themes/my-theme` 口径，别写家目录绝对路径）。

## 不许

- 不改 `src/`、`data/`、`CMakeLists.txt`、`tools/panel/`、`tools/settings_ui/`；只改 `tools/huixin-theme`、`docs/THEME.md`、`docs/verification/b306.md`、`VERSION`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不执行 `fcitx5`、`fcitx5-remote`、`systemctl`、`dpkg`、`apt`；不读写真实 `~/.config/fcitx5/` 与 `~/.local/share/fcitx5/`（自检一律临时根）；`check` 本身只读。
- 不引入 python / jq / identify 依赖（PNG 头自己读字节）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/huixin-theme`：`check` 子命令、`usage` 更新、selftest 新断言。
- `docs/THEME.md` §4「验一下」小节。
- `VERSION` 第三位 +1。
- `docs/verification/b306.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./build/huixin-theme --selftest | tail -5` 与新增 check 断言的 PASS 行节选；
  - 临时 `HUIXIN_THEME_ROOT` / `XDG_CONFIG_HOME` 下好夹具与至少两种坏夹具的 `check` 原始输出（含 `item=` 行、`hint=`、汇总行与 `echo rc=$?`）；
  - `--json` 一行原始输出与 `--quiet` 一行；
  - `./scripts/check-cli-selftest.sh | tail -3` 与 `huixin-theme` 相关 PASS 行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb | tail -1`、`./scripts/check-deb.sh … | tail -1`。
- `## 4. 结论` 一节逐条核对验收点，每条指到 §3 的具体输出行。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 2 次。第 3 次 Bash 之前先写 `docs/verification/b306.md` 骨架，第 8 次之前必须改过 `tools/huixin-theme`。

**第 10 分钟前先建 `docs/verification/b306.md` 骨架**（节标题 + 口径写满），再写代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
