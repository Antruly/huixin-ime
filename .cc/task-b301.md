你在仓库 ~/dev/huixin-ime 里工作。先读 `data/themes/huixin/theme.conf`（朱砂/纸墨，当前默认，圆角靠 panel.png/highlight.png 烤色）、`data/themes/huixin-ivory/`、`tools/huixin-theme`（`list`/别名映射/`--selftest`）、`tools/panel/panel.cpp` 的皮肤映射（B292 里加的主题→配色表）、`tools/settings_ui/`（B299 的皮肤卡片页）、`CMakeLists.txt` 的 `install(DIRECTORY data/themes/...)`。

# 任务：B301 第二套皮肤「清新·亮蓝」——亮色蓝字、淡蓝高亮，像搜狗那种干净亮色皮

## 用户原话

> 「皮肤做两套，目前朱砂这套，默认，然后还有一套清新的，亮色 蓝字底色的，类似搜狗的皮肤」

## 目标

在现有朱砂/纸墨（`huixin`，保持**默认**）之外，新增一套亮色蓝系主题 **`huixin-fresh`**（中文名「会心·清新」），其它三套（ink/ivory/contrast）保留不动。注册到所有列出皮肤的地方。

## 配色（照做，可微调但保持「白底 + 蓝字 + 淡蓝高亮 + 无红」）

| 元素 | 值 |
|---|---|
| 面板底 | `#F7FBFF` |
| 面板描边 | `#D3E2F0`（1px） |
| 候选正文/序号 | `#1B3A5C` |
| 高亮候选字/序号 | `#1F6FD0`（亮蓝） |
| 高亮底 | `#DCEBFA`（淡蓝，圆角 6px，**无描边**） |
| 高亮描边 | `BorderWidth=0` / `BorderColor=#DCEBFA` |
| AccentColorField | 同 huixin：只留 `Input Panel Border`、`Menu Border`、`Menu Separator`、`Menu Selected Item Background`（**不要** Highlight 两条，避免 GNOME 蓝强调色把字改白） |
| 其他 | `LabelTextSizeFactor=90`、`PageButtonAlignment=Last Candidate`、`ScaleWithDPI=True`、`Version=1`、`Author=zhuweiye`、`Name=Huixin Fresh`、`Name[zh_CN]=会心·清新` |

- PNG：用 PIL 生成 `panel.png`（48×48，8px 圆角，填充 `#F7FBFF`，描边 1px `#D3E2F0`）与 `highlight.png`（48×48，6px 圆角，填充 `#DCEBFA`，无描边），8× 超采样后 LANCZOS 缩回；`prev.svg`/`next.svg`/`radio.svg`/`arrow.svg` 从 `data/themes/huixin/` 复制

## 要做的

1. 新建 `data/themes/huixin-fresh/`（theme.conf + 2 个 png（panel.png、highlight.png）+ 4 个 svg（prev/next/radio/arrow），共 7 个文件，与 `data/themes/huixin/` 同构）
2. **CMake**：`install(DIRECTORY data/themes/huixin-fresh ...)` 加入安装列表（与 huixin-ink 等同批）
3. **`huixin-theme`**：`list` 里加 `huixin-fresh` 并标中文名「会心·清新」；别名 `fresh→huixin-fresh`；默认名仍是 `huixin`（不带参数 `on` 切回朱砂）；`--selftest` 加断言：list 含 fresh、别名展开正确
4. **悬浮条/设置中心**：B292 的主题→配色表、B299 的皮肤卡片页里加第 5 张卡（色块用 `#F7FBFF` 底 + `#1F6FD0` 字 + `#DCEBFA` 高亮），选中调 `huixin-theme on fresh`
5. **`check-deb.sh`**：确认包里带 `/usr/share/fcitx5/themes/huixin-fresh/theme.conf` 与两张 png
6. 文档 `docs/verification/b301.md`：两套皮肤对照表（朱砂 vs 清新）、如何切换、恢复默认

## 验收（硬指标，贴原始输出）

- `ls data/themes/huixin-fresh` 列出 7 个文件；`python3 -c` 读两 png 尺寸 48×48（贴输出）
- `huixin-theme --selftest` 贴 total/pass；`huixin-theme list` 输出里含 `huixin-fresh`
- `check-deb` 全过（当前基线 total=50），含 `usr/share/fcitx5/themes/huixin-fresh/theme.conf`
- `./scripts/build.sh`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
