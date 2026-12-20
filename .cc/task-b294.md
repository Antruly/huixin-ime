你在仓库 ~/dev/huixin-ime 里工作。先读 `tools/panel/panel.cpp` 的 `onButtonClicked`（`huixin-symbols` / `huixin-emoji` / `huixin-vkeyboard` 现在只 `showToast` 占位，见 `docs/verification/b8.md` 的降级说明）、`tools/panel/panel.h`、`data/emoji.tsv`（303 条）、`data/symbols.tsv`，以及 `src/fcitx5/huixin.cpp` 的面板 socket 收消息处（`panelSocketPath()` 对应端）。

# 任务：B294 面板三按钮做实——表情/颜文字选择器、符号选择器、软键盘

## 用户原话

> 「然后支持选表情和颜文字什么的，目前悬浮窗口点表情都无法查看表情和这些，还有点键盘需要软键盘实现把」

## 现状（已核实）

- 悬浮条有「符号 / 表情 / 键盘」三个按钮，但点击只弹 toast（`panel.cpp` 约 314–323 行），没有任何选择界面
- `data/emoji.tsv` 303 条、`data/symbols.tsv` 78 条都已随包；**没有颜文字（kaomoji）数据**
- 插件与面板之间有本地 socket 通道（b293 要加的 `alt` 消息也走这条），插件能 `commitString`

## 要做的

1. **面板 → 插件的「上屏文本」消息**：socket 加一条 `commit` 消息 `{text:"…"}`，插件收到后对当前 inputContext 调 `commitString(text)`（并记进 context tail，密码框场景不接）
2. **表情/颜文字选择器**（点「表情」打开）
   - 面板弹一个无边框小窗（复用 b293 浮层的窗口基类/样式：圆角 8px、纸墨配色、不抢焦点），**Tab 分两页：表情 / 颜文字**，网格排列（每页 24–30 个），底部有「上一页 / 下一页」与页码
   - 数据：表情读 `data/emoji.tsv`（随包路径 `/usr/share/huixin/emoji.tsv`，找不到时按 `%APPDATA%`/XDG 兜底）；**新建 `data/kaomoji.tsv`**（≥80 条常用颜文字，如 `(╯°□°）╯︵ ┻━┻`、`( ͡° ͜ʖ ͡°)`、`ヾ(≧▽≦*)o`、`(´・ω・\`)`、`QAQ`、`uwu` 等，`分类<TAB>文本` 两列，CMake 安装进包）
   - 点一个格子 → 发 `commit` → 面板收起选择器（或保持打开以便连点，选一种写进文档）
3. **符号选择器**（点「符号」）同样用网格，读 `data/symbols.tsv`，点选 → `commit`
4. **软键盘**（点「键盘」打开）
   - 面板弹一个 QWERTY 小键盘（无边框、不抢焦点）：字母行 `qwertyuiop / asdfghjkl / zxcvbnm` + `空格` `⌫` `⏎` `中英` 键；
   - 点字母键 → 发 `commit` 该字母（或发 `key` 消息让插件模拟按键，二选一；**空格/回车/退格必须走 `key` 让插件处理**，这样拼音组句、标点、学习都正常）
   - socket 加 `key` 消息 `{sym:"BackSpace"|"Return"|"space"|"a"…}`，插件用 `fcitx::Key` 构造后走现有 `keyEvent` 路径
   - 键盘开/关：再次点「键盘」按钮关闭；Esc 或点别处不关（靠按钮关）
5. **`--selftest`**：新增 `emoji_grid=ok`、`kaomoji=ok`、`vkeyboard=ok`，原七字段（`config/lock/dbus/map/click_hides/no_accept_focus/logo`）不变；颜文字条数断言 `kaomoji>=80`
6. **`check-deb.sh`**：校验包里带 `/usr/share/huixin/kaomoji.tsv`
7. 文档：`docs/verification/b294.md` 写清三条入口、数据文件位置、真机确认项（人测点击上屏）

## 验收（硬指标，贴原始输出）

- 面板 `--selftest` 贴出 `… logo=ok emoji_grid=ok kaomoji=ok vkeyboard=ok`
- `wc -l data/kaomoji.tsv` ≥ 80（贴输出）
- 探针/自测模拟：发 `commit` 文本 → 假 inputContext 收到 `commitString`；发 `key` BackSpace/Return/space → 走 `keyEvent`（贴断言行）
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；选择器/软键盘都不许抢焦点（`WA_ShowWithoutActivating`、`Qt::WindowDoesNotAcceptFocus`）
- 不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
