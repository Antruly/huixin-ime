# 任务：主题预览：huixin-theme preview 生成候选窗 SVG 色卡（b309，Closes #1313）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

主题现在只能 `on` 切过去肉眼看候选窗；自定义或改过色的主题、待分享的主题包没有不依赖 fcitx5 的先看办法。本单给 `huixin-theme` 加只读子命令 `preview`，按 theme.conf 色值画一张候选窗 SVG 色卡。

## 已核实事实

- `tools/huixin-theme` 2134 行（当前 `origin/main` 949849f），bash 脚本，`@HUIXIN_VERSION@` 由 CMake 替换；`./tools/huixin-theme --selftest | tail -1` 当前 = `total=87 pass=87 fail=0`。
- 子命令分发在 `:2050` 起：`--selftest` 最前（`:2053`），然后解析 `--json` / `--quiet` 到 `json_args`（`:2064-2080`），再按 `$1` 进 `show` / `list` / `install` / `setup` / `on` / `off` / `check` / `export` / `import`。
- `usage()` :92（heredoc 到 :118），首行用法列表把子命令列在 `[...]` 里；文件头注释 :5-18 也逐个列子命令。两处都要加 `preview`。
- 现成助手：`resolve_theme()` :277 把 `ink`/`ivory`/`contrast`/`fresh`/`neon` 映射成全名；`theme_dir()` :289 按 `主题根/名字` 优先、`用户主题根/名字` 其次找目录，找不到返回 1；`theme_file()` :301 找可读 `theme.conf`；`section_key_raw()` :762 按段名+键名读原始值（找不到返回非 0）；`json_str()` :395 转义 JSON 字符串。
- 体检要求的 8 个必填色值在 `check_theme_dir()` `:879-895`：`InputPanel:NormalColor`、`InputPanel:HighlightColor`、`InputPanel:HighlightCandidateColor`、`InputPanel:HighlightBackgroundColor`、`InputPanel:CandidateLabelColor`、`InputPanel/Background:Color`、`InputPanel/Background:BorderColor`、`InputPanel/Highlight:Color`，都要求 `^#[0-9A-Fa-f]{6}$`。
- `data/themes/huixin/theme.conf` 实际值：`[InputPanel]` :14 `NormalColor=#1C2430`、:15 `HighlightColor=#1C2430`、:16 `HighlightBackgroundColor=#EFDACC`、:17 `HighlightCandidateColor=#C9492F`、:18 `CandidateLabelColor=#7C7568`；`[InputPanel/Background]` :39 `Color=#F4EEE2`、:40 `BorderColor=#D9D2C4`；`[InputPanel/Highlight]` :51 `Color=#EFDACC`。
- 现有退出码约定：`export` 未知名字 2、目录不存在 3、体检/写失败 1（`cmd_export()` :1026-1041）；`check` 未知名字 2、目录不存在 3（`:1940-1946`）。
- 自检块 `selftest()` :1378；`st_run <期望rc> <函数> [参数…]`、`st_run_quiet`、`st_cli` 与 `st_check "<名称>" <1/0>` 在 :1450 附近；export/import 自检在 :1946-2046，最后 :2047 打印 `total=… pass=… fail=…`。
- `docs/THEME.md`：`## 4. 做一套自己的主题` :209，`### 分享给朋友（export / import）` :258，`### 验一下` :292，`## 5. 出问题怎么退回去` :335。
- 当前 `VERSION` 0.4.38。

## 要做

1. 加 `cmd_preview()`（放在 `cmd_export` 前），签名 `cmd_preview <名字> [输出文件]`：
   - 名字缺省 `huixin`，先 `resolve_theme`；`theme_dir` 找不到时照 export 的判法：名字带 `/` 或属于 `packaged_themes` → `error=主题目录不存在 <名字>` + `hint=` 到 stderr、返回 3，否则 `error=未知主题 <名字>`、返回 2。
   - 输出文件缺省 `./<名字>-preview.svg`；若该路径是目录，`error=写预览失败 <路径>` 到 stderr、返回 1。
   - 用 `section_key_raw` 读上面 8 个色值；任一缺失或不是 `^#[0-9A-Fa-f]{6}$` 时，`error=主题色值不完整 <名字>` + `hint=先跑 huixin-theme check <名字>` 到 stderr、返回 1，**不产出文件**。
   - 生成固定 320×120 的 SVG：`xmlns="http://www.w3.org/2000/svg"`、`width="320"` `height="120"` `viewBox="0 0 320 120"`。画一个圆角候选窗面板（4 个候选格子，约 2×2 或一行四格都行）：用 `Background Color` 当面板底、`Border Color` 当描边、`InputPanel NormalColor` 当普通候选字、`CandidateLabelColor` 当序号、`HighlightBackgroundColor` 当第一格高亮底、`HighlightCandidateColor` 当第一格高亮字；第一格序号写 `1`、字写 `会心`，其余写 `主题预览` 这类示例字。**SVG 必须把 6 个色值原样以 `#RRGGBB` 写进文件**（属性或 style 都行，大小写照抄 theme.conf 的值），不含任何外部引用、不嵌 png。
   - 原子写：同目录临时文件写好再 `mv -f`（可照抄 `cmd_export` 的 `tmp_out` 写法）；成功文本输出 `theme=<名字> file=<输出文件> bytes=<字节数>`，`--json` 输出 `{"ok":true,"theme":...,"file":...,"bytes":...}`；`--quiet` 同文本汇总行。
2. 分发块 `case "${1:-}" in` 加 `preview)`：参数多于 2 个时 `error=用法: huixin-theme preview [名字] [输出文件]` 到 stderr、`usage >&2`、退出 2；否则 `cmd_preview "${2:-}" "${3:-}"`、`exit $?`。该子命令只读，不碰 `classicui.conf`、不调 D-Bus、不调用 fcitx5。
3. `usage()` 首行与子命令列表、文件头注释都补 `preview [名字] [输出文件]`；退出码行说明 preview 的 1/2/3 含义。
4. `docs/THEME.md`：在 `### 分享给朋友（export / import）` 之前或 `### 验一下` 之后加一小节 `### 看一眼效果（preview）`，写用法、默认输出文件名、示例输出 `theme=huixin file=… bytes=…`、退出码 1/2/3，说明只读、不依赖 fcitx5；不写家目录绝对路径。
5. `selftest()` 在 export 自检之后、汇总打印前加断言（至少 5 条，`total` 至少 92）：
   - `./build/huixin-theme preview huixin <临时根>/pv.svg` 返回 0，文本 `theme=huixin file=<路径> bytes=<实际字节数>` 精确匹配，文件非空，`grep` 到 `width="320"`、`height="120"` 与 6 个色值 `#1C2430` `#C9492F` `#EFDACC` `#F4EEE2` `#D9D2C4` `#7C7568`；
   - 再生成一次 `cmp -s` 字节一致；
   - `--json` 输出精确匹配 `{"ok":true,"theme":"huixin","file":...,"bytes":...}`；
   - `preview no-such-name` 返回 2 且无输出文件；`preview "${selftest_tmp}/no-dir" <路径>` 返回 3；
   - 造一份缺 `[InputPanel] NormalColor` 的 theme.conf 目录（copytree 到临时根下的 `badpv`，删掉那一行），`cmd_preview badpv <路径>` 返回 1、stderr 含 `色值不完整`、输出文件不存在。
6. `VERSION` 第三位 +1（0.4.38 → 0.4.39）。

## 不许

- 不改 `src/`、`data/`、`CMakeLists.txt`、`tools/settings_ui/`、`tools/panel/`；只改 `tools/huixin-theme`、`docs/THEME.md`、`docs/verification/b309.md`、`VERSION`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不执行 `fcitx5`、`fcitx5-remote`、`systemctl`、`dpkg`、`apt`；不读写真实 `~/.config/fcitx5/` 与 `~/.local/share/fcitx5/`（自检一律临时根）。
- 不引入 python / jq / rsvg 依赖，不调用 fcitx5；SVG 全用 shell 拼。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。
- 不改已有 export/import 的行为与既有 87 条断言。

## 交付物

- `tools/huixin-theme`：`cmd_preview`、`preview)` 分发、`usage` 与头注释、selftest 新断言（`total` ≥ 92）。
- `docs/THEME.md` 新增 `### 看一眼效果（preview）`。
- `VERSION` 0.4.38 → 0.4.39。
- `docs/verification/b309.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-theme --selftest | tail -6`（含新断言 PASS 行）与 `total=… pass=… fail=…`；
  - `./build/huixin-theme preview huixin <临时根>/p.svg`、`preview ink <临时根>/i.svg`、`--json preview huixin <临时根>/j.svg` 的原始输出；
  - 两条 `grep -o '#[0-9A-Fa-f]\{6\}' <临时根>/p.svg | sort -u` 或 `grep -c` 证明 6 个色值在文件里；
  - `./scripts/check-cli-selftest.sh | tail -3`；
  - `./scripts/build.sh --deb && ./scripts/check-deb.sh build/huixin-ime_0.4.39_amd64.deb | tail -1`。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 50 轮，构建最多 3 次。第 10 分钟前先建 `docs/verification/b309.md` 骨架（节标题 + 口径写满），第 20 轮前写完 `cmd_preview` 与分发，第 35 轮前跑通 `--selftest`。

**第 10 分钟前先建 `docs/verification/b309.md` 骨架**，再动 `tools/huixin-theme`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
