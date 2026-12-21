你在仓库 ~/dev/huixin-ime 里工作。先读 `tools/panel/panel.cpp`（`buttonSpecs()` 图标按钮、`logo_` 点击、右键菜单、B299 图标化后的按钮与 `--selftest` 字段）、`tools/settings_ui/main.cpp` 皮肤页（卡片/自定义调色板/导出导入/体检）、`tools/huixin-theme`、`src/fcitx5/huixin.cpp` 的中英（`currentInputMethod`/`keyboard-us`）与标点（`Punctuation`/`SmartPunctuation` 配置）以及 B318 的 fullwidth 消息通道。

# 任务：B330 悬浮条升级——点 logo 弹网格多选菜单（管工具栏显示哪些按钮）+ 加中英切换、中英标点、设置入口、皮肤选择小窗

## 用户原话（要点）

> 「点击那个 logo 应该出现一个小 ui 菜单（网格类型多勾选设置的），支持工具栏显示哪些工具，因为目前很多了，后面还得加中英文切换，显示中和英字，点击支持切换，然后中英文 标点（；。 切 ;.）支持切换点击，两套，设置按钮（不显示也支持右键选设置打开），皮肤切换，点击（衣服的图标），单独出现小窗口只显示全部皮肤支持选择切换，也支持点击进入设置页面自定义皮肤等」

## 要做的

1. **logo 点击 → 网格多选菜单**（替代现在点击直接打开 GitHub；GitHub 移到右键菜单里）
   - 无边框小弹窗，网格（3 列）列出所有可显示的工具栏按钮：`中/英`、`标点`、`表情`、`符号`、`全半`、`键盘`、`皮肤`、`设置`、`隐藏(×)`、`logo`；每格带 **复选框**（勾选=在工具栏显示）
   - 点格子即时生效（工具栏重排/增删按钮），**配置写入 `~/.config/huixin/panel.conf`**（键如 `Show.zh_en=true` 等形式），重启后保留
   - 菜单底部一行：「打开设置中心…」「打开 GitHub」（GitHub 从 logo 默认点击改到这里）
   - 菜单不抢焦点、不触发面板隐藏（沿用 `lastClickMs_` 防隐藏）
2. **新增按钮**（每个都可在上面的网格里勾掉）：
   - **中英切换**：图标显示 `中` 或 `英`（两态，当前态），点击切换 fcitx5 当前输入法到会心中文层 / 英文键盘（`keyboard-us`），切换后图标随之更新
   - **标点切换**：两态图标 `；。`（中文标点）与 `;.`（英文/半角标点），点击切换 `Punctuation` 配置（经 `huixin-settings` 写 `~/.config/fcitx5/conf/huixin.conf` + D-Bus `ReloadAddonConfig("huixin")`）——图标显示当前状态
   - **设置**：⚙（可隐藏；不显示时右键菜单里仍有「设置…」）
   - **皮肤（衣服图标）**：点击弹出**独立小窗**，只列全部皮肤（色块缩略图：huixin / huixin-ivory / huixin-ink / huixin-contrast / huixin-fresh / huixin-neon + 自定义），点一下即切换（走 `huixin-theme on <名>`，非阻塞）+ 高亮当前；小窗底部「打开设置中心皮肤页…」按钮进入设置中心皮肤自定义
3. **工具栏宽度管理**：按钮多时允许换行或滚动；面板宽度自适应，图标按钮统一尺寸；每次增减/切换皮肤后重排不闪烁
4. **配置项**（`panel.conf`）：`Show.zh_en`、`Show.punct`、`Show.emoji`、`Show.symbols`、`Show.fullwidth`、`Show.keyboard`、`Show.skin`、`Show.settings`、`Show.hide`、`Show.logo`（默认按当前全显示）；读取容错（缺键用默认）
5. **`--selftest` 新增断言**（原字段保留）：`logo_menu=ok`（网格项数 ≥8 且有复选框）、`toggle_zh_en=ok`、`toggle_punct=ok`、`skin_popup=ok`（小窗含 6+ 皮肤项）、`panel_conf_roundtrip=ok`（改勾选→写盘→读回一致）
6. 文档 `docs/verification/b330.md`：菜单项、配置键表、按钮两态图说明、真机确认留给人

## 验收（硬指标，贴原始输出）

- 面板 `--selftest` 贴 total/pass（含新字段）
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
