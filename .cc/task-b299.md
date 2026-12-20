你在仓库 ~/dev/huixin-ime 里工作。先读 `tools/panel/panel.cpp`（`buttonSpecs()` 现有 8 个文字按钮：设置/符号/表情/全半/键盘/短语/肤/×；`onButtonClicked`，样式表，`--selftest`）、`tools/phrases_gui/main.cpp`（已有 Qt5 短语表单窗口）、`tools/settings.cpp`（编译出的 `huixin-settings` C++ 命令行，支持 `list/get/set/reload/phrase/learn` 与 `--selftest`）、`tools/huixin-theme`、`src/fcitx5/config.h`（所有配置项：PageSize/DualTrack/Learning/Money/Punctuation/SmartPunctuation/Assoc/SmartSet/Fuzzy* 等）与 `src/fcitx5/config.cpp`（默认配置路径 `<xdg-config>/fcitx5/conf/huixin.conf`）。

# 任务：B299 悬浮条图标化 + 自有「设置中心」窗口（含 短语 / 皮肤 / 常用词导入 / 开关）

## 用户原话

> 「功能在悬浮工具栏别显示太多，就设置，可以用一个符号图标代表，表情也可以用一个表情符号代表，全半也可以用符号切换两个模式显示不一样，键盘就显示一个键盘，然后短语这个位置放设置，前面设置这个位置去掉，然后点设置应该是要显示自己的 ui 页面设置，然后短语可以在里面设置即可，包括其他的设置也是，就不需要开默认输入法那个设置，然后需要支持一键切换皮肤，选择皮肤什么的，还有常用词导入什么的」

## 一、悬浮条按钮改造（`huixin-panel`）

- 八个文字按钮改为 **5 个图标按钮 + ×**（共 6 个；当前 8 个里去掉「短语」与「肤」——短语移进设置中心，皮肤切换移进设置中心皮肤页；用符号/emoji/单字做图标，`QToolButton` 字号调到读得清；hover 显示中文 tooltip）：
  1. **设置**（齿轮/`⚙` 符号）——放在原「短语」的位置（最右，`×` 之前）
  2. **表情**（`☺` 或 `😀`）
  3. **符号**（`⁂` 或 `§`）
  4. **全半**（两态显示不同：全角 `Ａ`、半角 `A`，当前态高亮/变色；点击切换并即时改图标）
  5. **键盘**（`⌨`）
  6. `×`（隐藏）
  - 原「短语」文字按钮去掉（移进设置中心）；原最左「设置」位置去掉（只保留一个“设置”按钮 = 上面第 1 个）；原「肤」按钮去掉（皮肤切换在设置中心皮肤页）
- 图标按钮统一 36×30（logo 24×24 保留），hover/press 沿用主题配色（B292 的换肤映射）
- `--selftest`：新增 `icons=ok`、`fullwidth_toggle=ok`；当前实际字段 `config/lock/dbus/map/click_hides/no_accept_focus/logo/emoji_grid/kaomoji/vkeyboard/theme_menu/skin_follow/logo_px/alt_overlay/phrases_gui` 保留（贴总行）

## 二、自有「设置中心」窗口（新工具 `tools/settings_ui/`，Qt5，可执行 `huixin-settings-ui`）

- 点悬浮条「设置」→ `switchToHuixin()` 后启动 `huixin-settings-ui`（缺失回退 `huixin-settings --help` 文本），**不自启 fcitx5-configtool**
- 窗口：左侧竖向 Tab（或顶部），纸墨风格（与 B292 主题一致），至少 5 页：
  1. **常规**：所有 `config.h` 里的布尔/数值项做成开关/下拉/数字框（PageSize、DualTrack、Learning、Punctuation、SmartPunctuation、Assoc、SmartSet、SmartSetSeconds、FuzzyZhiChiShi/FuzzyNL/FuzzyNasal、Money、Shuangpin、ShowFullPinyin、RetopSeconds…）；改一项即写配置（用 `src/fcitx5/config.cpp` 的 `defaultConfigPath()`，即 `~/.config/fcitx5/conf/huixin.conf`；自检用临时路径，别写用户真实配置），写盘后调用 `huixin-settings reload`（内部走 `fcitx5-remote -r` 或 D-Bus `ReloadConfig`，自检里不执行），真机生效标待人工
  2. **短语**：内嵌现有 `phrases_gui` 的表格/表单（复用其代码或直接调用；支持增删改、保存到 `~/.config/huixin/phrases.txt`，保存即生效——走 B295 的机制）
  3. **皮肤**：四个主题卡片（huixin / huixin-ink / huixin-ivory / huixin-contrast）缩略色块预览，点选 = `huixin-theme on <名>`（写 classicui.conf 含 Font），「还原原主题」= `huixin-theme off`
  4. **词库导入**：选一个 txt 文件（QFileDialog）→ 调 `huixin-import` 或直接把词写入用户词库（先读 `tools/import.cpp` 现有入口与格式），显示导入条数；也支持「查看当前用户词库」
  5. **关于**：版本（`huixin-settings-ui --version --json` 输出裸版本单行 JSON）、仓库链接（点开 GitHub）
- `huixin-settings-ui --selftest`：至少断言 5 页构造成功、开关读写能落盘（临时目录）、皮肤卡片 4 张、不崩（headless `QT_QPA_PLATFORM=offscreen` 可跑）
- `check-deb.sh` 覆盖 `usr/bin/huixin-settings-ui`；`check-cli-selftest.sh` 加入它（`--version --json` 断言）

## 三、右键菜单（用户原话：「悬浮工具那个叉，可以做成右键菜单选关闭或隐藏什么的」）

- `huixin-panel` 支持**右键菜单**（在面板空白处或 `×` 上右键都弹）：`隐藏（稍后自动显示）`、`关闭面板（退出进程）`、`设置…`、`关于`（菜单项 ≥3）
- `×` 左键行为不变（= 隐藏）；`关闭面板` 等价 `QCoreApplication::quit()`（不删开机自启、不改配置；下次登录自动回来）
- 右键菜单不抢焦点、弹菜单时沿用 `lastClickMs_` 防隐藏；菜单样式跟当前皮肤配色（B292 的映射）
- `--selftest` 增加 `context_menu=ok`（能构造出含「隐藏」「关闭」「关于」的菜单）

## 验收（硬指标，贴原始输出）

- 面板 `--selftest` 贴总行（含新字段）
- `huixin-settings-ui --selftest` 贴 `total=… pass=… fail=0`；`QT_QPA_PLATFORM=offscreen` 下也过
- `huixin-settings-ui --version --json` 单行 `{"version":"…"}`
- 写配置断言：改 PageSize→落盘→读回一致（贴两行文件内容）
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `docs/verification/b299.md`：按钮前后对照、设置窗口 5 页说明、真机确认项留人

## 硬规则

- 不许碰用户桌面、不许自启 fcitx5-configtool；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
