# 任务：自定义皮肤：设置中心调色板生成 huixin-custom 主题并一键应用（b305，Closes #1301）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

设置中心「皮肤」页只有六张固定卡片。用户想要「像轻简那样自己的皮肤」，现在只能手抄 `docs/THEME.md` §4：`cp -r` 主题目录、改 `theme.conf`、自己画两张 png。本单把它做成设置中心里的调色板：六个颜色选完点一下，在 `~/.local/share/fcitx5/themes/huixin-custom/` 生成完整主题并 `huixin-theme on huixin-custom` 应用（B304 之后会自动热重载，候选窗即时换色）。

## 已核实事实

- `tools/settings_ui/main.cpp`：`ThemeSpec`（:1802）、`themeSpecs()` 六套（:1811）、`SkinPage`（:1914），`applyTheme()`（:1938）调 `runThemeTool({"on", theme})`，`restoreTheme()`（:1952）调 `off`，`buildUi()`（:1967）是卡片一行 + 「还原原主题」按钮 + `hint_`，`runThemeTool()`（:2037）只看退出码、等待 4 秒。`xdgDir(const char*, const char*)` 已有（:104；`configBaseDir()` :112 等都用它）。
- `--selftest` 在 `runSelftest()`（:4611）：`QTemporaryDir` + `WindowOptions`（`classicUiPath` / `liveTools=false` / `learningDir` / `phrasesPath` / `userDictPath`），皮肤卡片断言 `skin-cards` 在 :4757；总行 `total=… pass=… fail=0` 在 `runSelftest()` 末尾。
- `tools/huixin-theme` 已支持用户主题根：`user_theme_root=${data_home}/fcitx5/themes`（:84）；`resolve_theme()`（:269）未知名字原样返回；`theme_dir()`（:281）、`theme_file()`（:293）、`cmd_list()`（:422）都会看系统根与用户根。所以只要生成 `~/.local/share/fcitx5/themes/huixin-custom/{theme.conf,panel.png,highlight.png,arrow.svg,next.svg,prev.svg,radio.svg}`，`huixin-theme on huixin-custom` 不用改脚本就能用。
- `data/themes/huixin/theme.conf` 的颜色键：`[InputPanel]` 的 `NormalColor`、`HighlightColor`、`HighlightBackgroundColor`、`HighlightCandidateColor`、`CandidateLabelColor`、`HighlightCandidateLabelColor`；`[InputPanel/Background]` 的 `Color`、`BorderColor`、`BorderWidth=1`；`[InputPanel/Highlight]` 的 `Color`、`BorderColor`（与底同色）、`BorderWidth=0`；`Image=` 引用 `panel.png`、`highlight.png`、四个 svg（:38 / :50 / :62 / :71 / :102 / :105）。
- `data/themes/huixin/panel.png` 是 48×48 圆角 8 填底 + 1px 描边；`highlight.png` 48×48 圆角 6 填高亮底、无描边（8× 超采样缩回，四角透明）。四个 svg 179–261 字节，`fill` 是文字色（如 `arrow.svg` 的 `fill="#2B3442"`）。
- `tools/panel/panel.cpp:1684-1689` 的 `skinTimer_` 每 1000ms 读 `classicui.conf` 的 `Theme=` 跟随换肤，应用 `huixin-custom` 后悬浮条自动换色。
- `scripts/check-cli-selftest.sh` 的 tools 列表里有 `huixin-settings-ui`，会跑 `--selftest`。
- 当前 `VERSION` 0.4.34（开工时 `cat VERSION` 现读，第三位 +1）。

## 要做

1. 在 `tools/settings_ui/main.cpp` 加自定义主题生成函数（纯 Qt，`QImage` / `QPainter` / `QFile`，不调外部命令）：入参是 data 根目录与六个 `QColor`（背景、描边、文字、序号、高亮文字、高亮底），写 `<data 根>/fcitx5/themes/huixin-custom/`：
   - `theme.conf`：与 `data/themes/huixin/theme.conf` 同结构同键序（Metadata / InputPanel / TextMargin / ContentMargin / Background / Highlight / Margin / PageButtonAlignment 等全保留）；`Name=Huixin Custom`、`Name[zh_CN]=自定义`；六色落位：背景 → `[InputPanel/Background] Color`，描边 → `[InputPanel/Background] BorderColor`，文字 → `NormalColor` 与 `HighlightColor`，序号 → `CandidateLabelColor`，高亮文字 → `HighlightCandidateColor` 与 `HighlightCandidateLabelColor`，高亮底 → `HighlightBackgroundColor` 与 `[InputPanel/Highlight] Color`（Highlight 的 `BorderColor` 与高亮底同色、`BorderWidth=0`）。
   - `panel.png`：48×48，圆角半径 8，填充背景色，描边 1px 描边色；8× 超采样（384×384 画完平滑缩回），圆角外透明。
   - `highlight.png`：48×48，圆角半径 6，填充高亮底，无描边，圆角外透明。
   - `arrow.svg` / `next.svg` / `prev.svg` / `radio.svg`：与 `data/themes/huixin/` 同名文件结构一致，`fill` 换成所选文字色。
   - 重复生成覆盖同名文件，目录里其它文件不动。
2. `SkinPage`（`buildUi()`）在卡片行下方、还原按钮上方加「自定义皮肤」区：
   - 六个带中文标签的色块按钮：背景 / 描边 / 文字 / 序号 / 高亮文字 / 高亮底，默认值 `#F4EEE2` / `#D9D2C4` / `#1C2430` / `#7C7568` / `#C9492F` / `#EFDACC`，点击弹 `QColorDialog::getColor` 选色，色块随之更新；
   - 「生成并应用」按钮（objectName `skinCustomApply`）：`liveTools_` 为真时生成到用户的 data 根并调 `runThemeTool({"on", "huixin-custom"})`，成功提示「已应用自定义皮肤: huixin-custom」，失败给错误提示（`setStatus(..., true)`）；`liveTools_=false` 只生成不调脚本。
   - SkinPage 加一个可注入目标根（构造参数或 setter），默认用户的 data 根，自检传临时目录，不许在自检里写用户家目录。
3. `runSelftest()` 新增 `skin-custom` 检查：在临时根调生成函数，断言 7 个文件存在且非空、`theme.conf` 含所选六色（逐色查）、两张 png 用 `QImage` 读回 48×48 且中心像素等于所选色且四角透明、四个 svg 含所选文字色；总行仍 `total=… pass=… fail=0`。
4. `docs/THEME.md`：§4 补「设置中心里选六个颜色生成并应用」的用法（生成目录 `huixin-custom`、六个颜色含义、怎么还原/删除），并把 §4 第 4 步「再 `fcitx5 -rd`」改成热重载口径（与 §2 一致）。

## 不许

- 不改 `tools/huixin-theme`、`tools/panel/`、`src/`、`data/`、`CMakeLists.txt`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不执行 `fcitx5`、`fcitx5-remote`、`systemctl`、`dpkg`、`apt`；不读写真实 `~/.config/fcitx5/` 与 `~/.local/share/fcitx5/`（自检一律临时根）。
- 只改 `tools/settings_ui/main.cpp`、`docs/THEME.md`、`docs/verification/b305.md`、`VERSION`（开工时现读，第三位 +1）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查），临时目录输出里的家目录路径改写成 `~/…` 或相对路径。

## 交付物

- `tools/settings_ui/main.cpp` 的生成函数、SkinPage 自定义区与 `skin-custom` 自检项。
- `docs/THEME.md` §4 的新用法与热重载口径。
- `docs/verification/b305.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./build/huixin-settings-ui --selftest | tail -4` 与含 `skin-custom` 的原始 PASS 行；
  - 生成目录 `ls -l` 与 `theme.conf` 颜色行、两张 png 的 `file` 输出；
  - `./scripts/check-cli-selftest.sh | tail -3`、`./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `./scripts/check-deb.sh` 汇总行。
- `## 4. 结论` 逐条核对验收点，真机观感留人。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 2 次。第 3 次 Bash 之前先写 `docs/verification/b305.md` 骨架，第 8 次之前必须改过 `tools/settings_ui/main.cpp`。

**第 10 分钟前先建 `docs/verification/b305.md` 骨架**（节标题 + 口径写满），再写代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
