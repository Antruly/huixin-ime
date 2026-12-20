你在仓库 ~/dev/huixin-ime 里工作。先读 `assets/icons/`（有 `huixin.svg`、`huixin-bright.svg`、`huixin-light.svg`、`huixin-mono.svg`、`huixin-mono-small.svg`、`huixin-seal.svg`、`huixin-small.svg`，`assets/icons/png/` 有 `huixin-16/22/24.png` 与 `huixin-mono-16/22/24.png`）、`tools/panel/panel.cpp` 里 `logo_` 的创建（`QIcon::fromTheme("huixin")` + 回退 `/usr/share/icons/hicolor/128x128/apps/huixin.png`）与换肤逻辑（B292 加的主题→配色表）、`tools/huixin-theme`。

# 任务：B303 悬浮条 logo 随主题亮暗自动切换风格（默认彩色 / 深色主题单色亮版）

## 用户原话

> 「我记得 logo 也有好几个风格的，你可以切换，根据亮色和暗色，还有默认」

## 要做的

1. 在 `panel.cpp` 的换肤解析里加一档 **logo 风格**：
   - 浅色主题（`huixin`、`huixin-fresh`、`huixin-ivory`、`huixin-contrast`）→ 用彩色 **`huixin-24.png`**（默认）
   - 深色主题（`huixin-ink`、`huixin-neon`）→ 用单色亮版 **`huixin-mono-24.png`**（在深底上看得清）
   - 未知/读不到主题 → 默认彩色
2. 图标查找顺序：`/usr/share/icons/hicolor/*/apps/` 或随包路径下找对应 png（先 `QMimeDatabase`/直接拼路径两种都行，写清楚）；找不到时回退 `QIcon::fromTheme("huixin")`、再回退彩色
3. 换肤（点击菜单 / 外部 `huixin-theme on` 触发重绘）后**同步替换 `logo_->setIcon(...)`**
4. `--selftest` 断言 `logo_style=auto`：对 `huixin`（浅）与 `huixin-ink`（深）两套主题各解析出预期 png 文件名（`huixin-24.png` / `huixin-mono-24.png`），并保持 `logo_px=24` 与原七字段
5. 确认 `CMakeLists.txt` / 打包确实把 `assets/icons/png/*.png` 安装到系统图标目录（若只装了 128 就补 24/22/16 与 mono 版本）
6. 文档 `docs/verification/b303.md`：主题 → logo 风格对照表、真机确认项留人

## 验收（硬指标，贴原始输出）

- 面板 `--selftest` 输出含 `logo_style=auto logo_px=24` 与原字段
- `dpkg-deb -c` 或 `check-deb` 输出里能看到 `huixin-mono-24.png` 被安装（贴一行）
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
