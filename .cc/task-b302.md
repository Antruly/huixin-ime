你在仓库 ~/dev/huixin-ime 里工作。先读 `data/themes/huixin/theme.conf` 与 `data/themes/huixin-ink/theme.conf`（深色主题的键怎么写的），以及 `tools/huixin-theme`（`list`/别名/`--selftest`）、`tools/panel/panel.cpp` 的皮肤配色映射、`tools/settings_ui/` 的皮肤卡片页、`CMakeLists.txt` 的 themes 安装列表。

# 任务：B302 第三套皮肤「会心·霓虹」——游戏/科技风暗色，青紫霓虹高亮

## 用户原话

> 「可以再做一套，游戏科技风格的暗色，炫酷的皮肤」

## 目标

新增主题 **`huixin-neon`**（中文名「会心·霓虹」），深空底 + 青色霓虹高亮 + 紫色序号点缀，保留圆角。默认仍是 `huixin`（朱砂）。

## 配色（照做）

| 元素 | 值 |
|---|---|
| 面板底 | `#0B1020`（深空蓝黑） |
| 面板描边 | `#1E2A44`（1px） |
| 候选正文 | `#C9D6F2` |
| 序号（未选中） | `#5F7BA8` |
| 高亮候选字 | `#2CF2FF`（霓虹青） |
| 高亮候选序号 | `#FF3D9A`（霓虹粉紫） |
| 高亮底 | `#0E2C3F`（青底），圆角 6px，**无描边**（`BorderWidth=0`，`BorderColor=#0E2C3F`） |
| 面板描边高亮 | 无 |
| AccentColorField | 同 huixin：只留 `Input Panel Border`、`Menu Border`、`Menu Separator`、`Menu Selected Item Background`（不要 Highlight 两条） |
| 其他 | `LabelTextSizeFactor=90`、`PageButtonAlignment=Last Candidate`、`ScaleWithDPI=True`、`Version=1`、`Author=zhuweiye`、`Name=Huixin Neon`、`Name[zh_CN]=会心·霓虹` |

- PNG：PIL 生成 `panel.png`（48×48，8px 圆角，填充 `#0B1020`，描边 1px `#1E2A44`）与 `highlight.png`（48×48，6px 圆角，填充 `#0E2C3F`，无描边），8× 超采样 LANCZOS 缩回；`prev.svg`/`next.svg`/`radio.svg`/`arrow.svg` 从 `data/themes/huixin/` 复制（svg 若是深色线条，确认在深底上可见，必要时把 stroke 改 `#C9D6F2`）

## 要做的

1. 新建 `data/themes/huixin-neon/`（theme.conf + 2 png + 4 svg）
2. CMake 安装列表加入 `data/themes/huixin-neon`
3. `huixin-theme`：`list` 加 `huixin-neon`（中文「会心·霓虹」），别名 `neon→huixin-neon`；`--selftest` 断言 list 含它、别名展开正确
4. 悬浮条/设置中心：配色映射加 neon（悬浮条底 `#0B1020`、字 `#C9D6F2`、hover `rgba(44,242,255,.14)`、强调 `#2CF2FF`），皮肤卡片页加第 6 张（色块 `#0B1020` 底 + `#2CF2FF` 字 + `#0E2C3F` 高亮）；选中调 `huixin-theme on neon`
5. `check-deb.sh`：确认包里有 `/usr/share/fcitx5/themes/huixin-neon/theme.conf` 与两张 png
6. 文档 `docs/verification/b302.md`：三套皮肤对照表（朱砂 / 清新 / 霓虹）与切换方式

## 验收（硬指标，贴原始输出）

- `ls data/themes/huixin-neon` 7 个文件；两 png 48×48（贴输出）
- `huixin-theme --selftest` 贴 total/pass；`huixin-theme list` 含 `huixin-neon`
- `check-deb` 全过且含 neon 主题文件
- `./scripts/build.sh`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
