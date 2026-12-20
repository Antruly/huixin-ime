你在仓库 ~/dev/huixin-ime 里工作。先读 `assets/icons/`（有 `huixin.svg`、`huixin-bright.svg`、`huixin-light.svg`、`huixin-mono.svg`、`huixin-mono-small.svg`、`huixin-seal.svg`、`huixin-small.svg`；`assets/icons/png/` 有 `huixin-16/22/24.png` 与 `huixin-mono-16/22/24.png`。实测 `huixin-mono-24.png` 是纯黑透明底，只能放浅色背景；亮色版只有 SVG `huixin-bright.svg`（填充 `#F7F1E6`），还没有 PNG）、`tools/panel/panel.cpp` 里 logo 现有实现（`logoResourceFor(palette)`：`lightBackground` 选 `huixin-mono-24.png`，否则选 `huixin-24.png`；`applySkin()` 里 `logo_->setPixmap`；只有 `setWindowIcon` 用 `QIcon::fromTheme("huixin")`）、`tools/huixin-theme`、`CMakeLists.txt` 的图标安装（当前只把 `huixin-${size}.png` 装成 `huixin.png`，没有 mono/bright）。

# 任务：B303 悬浮条 logo 随主题亮暗自动切换风格（浅色用彩色 huixin-24 / 深色用亮色版 logo）

## 用户原话

> 「我记得 logo 也有好几个风格的，你可以切换，根据亮色和暗色，还有默认」

## 口径（已核实）

- 现有 `logo_` 是 `QLabel` + `QPixmap`，不是 `QIcon`；主题切换走 `applySkin()`，已会刷新 logo。
- `huixin-mono-24.png` 像素为纯黑（alpha 半透明），**不能**直接放深色主题（看不见）；深色底需要亮色版：从 `huixin-bright.svg` 渲染或把 mono 反白成 `#F7F1E6`，生成 `assets/icons/png/huixin-bright-24.png`（顺带 22/16 可选）。

## 要做的

1. 在 `panel.cpp` 的换肤解析里加 **logo 风格**：
   - 浅色主题（`huixin`、`huixin-fresh`、`huixin-ivory`、`huixin-contrast`）→ 彩色 **`huixin-24.png`**（默认）
   - 深色主题（`huixin-ink`、`huixin-neon`）→ 亮色版 **`huixin-bright-24.png`**（新生成，深底上看得清）
   - 未知/读不到主题 → 默认彩色
2. 资源加载沿用现有方式：优先 `:/huixin/icons/<png>` 内嵌资源，找不到回退 `huixin-24.png`，最终回退 `QIcon::fromTheme("huixin")`（写清顺序）
3. 换肤（点击菜单 / 外部 `huixin-theme on` 触发重绘）后同步替换 `logo_->setPixmap(...)`（现有 `applySkin` 已调用，确认新风格生效）
4. `--selftest` 断言 `logo_style=auto`：对 `huixin`（浅）与 `huixin-ink`（深）两套主题各解析出预期 png 文件名（`huixin-24.png` / `huixin-bright-24.png`），保持 `logo_px=24` 与原有全部字段（`config/lock/dbus/map/click_hides/no_accept_focus/logo/emoji_grid/kaomoji/vkeyboard/theme_menu/skin_follow/logo_px/alt_overlay/phrases_gui`）
5. `CMakeLists.txt` / 打包：确认 16/22/24 图标都安装（当前装了 huixin-16/22/24/48/128/256 并改名 huixin.png）；把 `huixin-bright-24.png`（及可选 mono/bright 小尺寸）也装进 `/usr/share/icons/hicolor/24x24/apps/`（别跟 huixin.png 重名）
6. 文档 `docs/verification/b303.md`：主题 → logo 文件对照表、真机确认项留人

## 验收（硬指标，贴原始输出）

- 面板 `--selftest` 输出含 `logo_style=auto logo_px=24` 与原有字段
- `check-deb` / `dpkg-deb -c` 输出里能看到 `huixin-bright-24.png` 被安装（贴一行）
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
